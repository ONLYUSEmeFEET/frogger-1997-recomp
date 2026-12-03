/*
 * Phase 3 Bonus & Archive Museum UI (4 Tabs):
 *   1. BONUS MAPS       - Launch ARN1, JUN3, CAV5, ISLAND, QB, FOR3, JUN2 (Proto)
 *   2. ARCHIVE GALLERY  - 16 verified prototype PNGs + cut-FMV archive notes
 *   3. 3D MODEL VIEWER  - Interactive OpenGL 3.3 viewer for 11 Build 06 ARN_*.XMR models + Ruins VAB audition
 *   4. DEV TIMELINE     - Strictly factual verified build-by-build timeline (Mar-Sep 1997)
 */
#include "museum_ui.h"
#include "menu_pages.h"
#include "ui_overlay.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

extern void FroggerWin32_PlayMenuHopSfx(void);
extern void FroggerWin32_PlayMenuConfirmSfx(void);
extern int  FroggerWin32_LoadRuinsVab(void);
extern void FroggerWin32_PlayRuinsCue(int prog, int tone, int note);
extern void FroggerWin32_CloseRuinsVab(void);

/* ============================================================================
 * 1. Bonus & Prototype Maps Catalog
 * ============================================================================ */
/* Playable prototype maps catalog is intentionally hidden from the Museum UI in v1.0. */
#if 0
typedef struct {
    int         map_id;
    const char* name;
    const char* origin;
    const char* desc1;
    const char* desc2;
} BonusMapEntry;

static const BonusMapEntry k_bonus_maps[] = {
    { 30, "ARN1 - ANCIENT RUINS (WORLD 10)",
      "BUILD 01 AUDIO + SANDSTONE SHOWCASE",
      "RECOVERED BUILD 01 RUINS.VH/VB SOUNDBANK (20 VAGS)",
      "5 COLLECTIBLE FROGS + RUINS ZONE COMPLETE MUSIC (L_TUNES4[5])" },
    { 20, "JUN3 - STATUE DRESSING ROOM",
      "1997-08-04 PSX BUILD 21 (33,528 B, 14X26)",
      "ART-TEAM PROTOTYPE STATUE DRESSING ROOM IN THEME_JUN",
      "RECOVERED FROM BUILD 21 FROGPSX.MWD SECTOR 5198" },
    {  4, "CAV5 - SNAIL RACE SANDBOX",
      "1997-07-03 PSX BUILD 04 (320,956 B, 70X70)",
      "MASSIVE 70X70 CAVE SANDBOX PROTOTYPE STAGE",
      "FULL-BRIGHT LIGHTING + SAFE SPAWN FALLBACK ENABLED" },
    { 60, "ISLAND - DEVELOPER TEST ISLAND",
      "RETAIL DISC RES_ISLAND_MAP (THEME_SUB)",
      "ORIGINAL MILLENNIUM TEST MAP WITH BOUNCY MUD PITS",
      "PRESENT ON RETAIL NTSC PS1 DISC IMAGE" },
    { 61, "QB - Q*BERT PYRAMID PROTOTYPE",
      "RETAIL DISC RES_QB_MAP (THEME_SUB)",
      "EARLY 1996/97 ISOMETRIC PYRAMID PROTOTYPE ON RETAIL DISC",
      "INCLUDES SAFE SPAWN & ISOMETRIC CAMERA OVERRIDE" },
    { 14, "FOR3 - RESTORED FOREST STAGE 3",
      "1997-08-04 PSX BUILD 21 (115,084 B, 30X30)",
      "COMPLETE 5-FROG CUT FOREST STAGE (ALSO IN RESTORED ARCADE)",
      "USES FULL 49-ENTRY FOREST TEXTURE TABLE (TXL_FOR2)" },
    { 21, "JUN2 - PROTOTYPE JUNGLE STAGE",
      "1997-08-04 PSX BUILD 21 (194,684 B, 26X58)",
      "PRE-BUILD 21 PLAYABLE JUNGLE STAGE (ALSO IN RESTORED ARCADE)",
      "PRESERVES RETAIL JUNGLE 1 ENDING-STATUES CUTSCENE" }
};
static const int k_bonus_map_count = (int)(sizeof(k_bonus_maps) / sizeof(k_bonus_maps[0]));
#endif

/* ============================================================================
 * 2. Archive Gallery Catalog (16 Verified Prototype PNGs + Cut FMV Notes)
 * ============================================================================ */
typedef struct {
    const char* rel_path;
    const char* title;
    const char* build_date;
    const char* note;
} GalleryEntry;

static const GalleryEntry k_gallery[] = {
    { "museum/gallery/01_m3_boot.png",      "MILESTONE 3 BOOT SCREEN",        "1997-03-19 PSX BUILD 2",    "EARLY PRE-RECODE PSX BOOT SCREEN" },
    { "museum/gallery/02_m3_caves.png",     "MILESTONE 3 CAVES",              "1997-03-19 PSX BUILD 2",    "EARLY CAVES PROTOTYPE GEOMETRY & LIGHTING" },
    { "museum/gallery/03_m3_desert.png",    "MILESTONE 3 DESERT",             "1997-03-19 PSX BUILD 2",    "EARLY DESERT PROTOTYPE STAGE" },
    { "museum/gallery/04_m3_forest.png",    "MILESTONE 3 FOREST",             "1997-03-19 PSX BUILD 2",    "EARLY FOREST PROTOTYPE STAGE" },
    { "museum/gallery/05_m3_sky.png",       "MILESTONE 3 SKY",                "1997-03-19 PSX BUILD 2",    "EARLY SKY PROTOTYPE STAGE" },
    { "museum/gallery/06_sp_frog.png",      "SONY PREVIEW FROGGER MODEL",     "1997-04-28 SONY PREVIEW",   "EARLY FROGGER 3D MODEL RENDER" },
    { "museum/gallery/07_sp_gen_frog.png",  "SONY PREVIEW GEN_FROG",          "1997-04-28 SONY PREVIEW",   "GEN_FROG PROTOTYPE ASSET VIEW" },
    { "museum/gallery/08_sp_cam_start.png", "SONY PREVIEW CAMERA START",      "1997-04-28 SONY PREVIEW",   "EARLY CAMERA START POSITION TEST" },
    { "museum/gallery/09_alpha_gatso.png",  "PSX ALPHA UNUSED GATSO ART",     "1997-06-02 PSX ALPHA",      "UNUSED ALPHA ART ASSET FROM JUNE 2 BUILD" },
    { "museum/gallery/10_alpha_cricket.png","PSX ALPHA BLUE CRICKET",         "1997-06-02 PSX ALPHA",      "EARLY BONUS BUG DESIGN (BLUE CRICKET)" },
    { "museum/gallery/11_alpha_caterp.png", "PSX ALPHA CATERPILLAR",          "1997-06-02 PSX ALPHA",      "EARLY BONUS BUG DESIGN (CATERPILLAR)" },
    { "museum/gallery/12_alpha_firefly.png","PSX ALPHA FAT FIREFLY",          "1997-06-02 PSX ALPHA",      "EARLY BONUS BUG DESIGN (FAT FIREFLY)" },
    { "museum/gallery/13_b01_airshow.png",  "BUILD 01 AIRSHOW ANTICS",        "1997-06-19 PSX BUILD 01",   "EARLY SKY STAGE SCREENSHOT (BUILD 01)" },
    { "museum/gallery/14_b01_barrel.png",   "BUILD 01 BANG BANG BARREL",      "1997-06-19 PSX BUILD 01",   "EARLY VOLCANO/SWAMP STAGE (BUILD 01)" },
    { "museum/gallery/15_winalpha_cav4.png","WINDOWS ALPHA CAV4",             "1997-06-29 WIN ALPHA",      "EARLY WINDOWS ALPHA CAVES 4 VIEW" },
    { "museum/gallery/16_winalpha_cav5.png","WINDOWS ALPHA CAV5",             "1997-06-29 WIN ALPHA",      "EARLY WINDOWS ALPHA CAV5 PROTOTYPE VIEW" }
};
static const int k_gallery_count = (int)(sizeof(k_gallery) / sizeof(k_gallery[0]));

/* ============================================================================
 * 3. Recovered 3D Models Catalog (11 Build 06 Ancient Ruins .XMR Models)
 * ============================================================================ */
typedef struct {
    const char* rel_path;
    const char* name;
    const char* source;
    int         ruins_prog;
} ModelEntry;

static const ModelEntry k_models[] = {
    { "museum/models/arn_scorpion.xmr",          "ARN_SCORPION.XMR",          "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 0 },
    { "museum/models/arn_stat_frog.xmr",         "ARN_STAT_FROG.XMR",         "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 1 },
    { "museum/models/arn_stat_dog.xmr",          "ARN_STAT_DOG.XMR",          "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 2 },
    { "museum/models/arn_stat_dog2.xmr",         "ARN_STAT_DOG2.XMR",         "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 3 },
    { "museum/models/arn_falling_tree.xmr",      "ARN_FALLING_TREE.XMR",      "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 4 },
    { "museum/models/arn_stat_falltreestump.xmr","ARN_STAT_FALLTREESTUMP.XMR","1997-07-11 BUILD 06 (THEME_JUN.WAD)", 5 },
    { "museum/models/arn_stat_boulder.xmr",      "ARN_STAT_BOULDER.XMR",      "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 6 },
    { "museum/models/arn_stat_rocks.xmr",        "ARN_STAT_ROCKS.XMR",        "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 7 },
    { "museum/models/arn_stat_rock.xmr",         "ARN_STAT_ROCK.XMR",         "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 8 },
    { "museum/models/arn_stat_rock2.xmr",        "ARN_STAT_ROCK2.XMR",        "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 9 },
    { "museum/models/arn_stat_stump.xmr",        "ARN_STAT_STUMP.XMR",        "1997-07-11 BUILD 06 (THEME_JUN.WAD)", 10 }
};
static const int k_model_count = (int)(sizeof(k_models) / sizeof(k_models[0]));

/* ============================================================================
 * 4. Factual Development Timeline (Strictly Verified Primary Facts)
 * ============================================================================ */
typedef struct {
    const char* date;
    const char* build;
    const char* facts;
} TimelineEntry;

static const TimelineEntry k_timeline[] = {
    { "1997-03-19", "PC MILESTONE 3 / PSX BUILD 2",
      "PRE-RECODE ENGINE; CONTAINS RUINED_1.MAP (85,736 B), RUINED_1.WAD (144,312 B), RIVER.MAP, MULTIP_1..4.MAP" },
    { "1997-04-28", "PSX SONY PREVIEW",
      "FROGPSX.MWD (641,024 B) + EARLY TUNE.STR (38,158,336 B); EARLY FROGGER MODEL & CAMERA TESTS" },
    { "1997-06-02", "PSX ALPHA",
      "FROGPSX.MWD (7,624,704 B); INTRO.STR (5,885,952 B) & MILLOGO.STR (2,109,440 B); RUINS.VH/VB PRESENT" },
    { "1997-06-13", "PSX E3 BUILD (UPDATED)",
      "FROGPSX.MWD (8,509,440 B); INTRO.STR EXPANDED TO 7,802,880 B; CAV5.MAP (12,888 B) & RUINS.VH/VB" },
    { "1997-06-19", "PSX BUILD 01",
      "FROGPSX.MWD (8,372,224 B); RUINS.VH (12,832 B) + RUINS.VB (191,200 B); ARN_VRAM.VLO (216 B)" },
    { "1997-06-29", "WINDOWS ALPHA",
      "FROGPSX.MWD (23,298,048 B); FIRST FULL WINDOWS ALPHA ARCHIVE WITH CAV1..CAV5" },
    { "1997-07-03", "PSX BUILD 04",
      "FROGPSX.MWD (13,723,648 B); CAV5.MAP EXPANDS TO 320,956 B (70X70); FOR3.MAP AT 126,084 B" },
    { "1997-07-11", "PSX BUILD 06",
      "FROGPSX.MWD (16,328,704 B); 11 ARN_*.XMR MODELS IN THEME_JUN.WAD; REAL DESM.MAP (168,028 B) & FOR3 (127,076 B)" },
    { "1997-07-13", "PSX BUILD 07",
      "FROGPSX.MWD (16,261,120 B); FIRST DISTINCT JUN2.MAP (7,568 B) IN THEME_JUN" },
    { "1997-07-17", "PSX BUILD 11 (BETA)",
      "FROGPSX.MWD (16,564,224 B); LAST BUILD WITH RUINS.VH/VB PSX VAB; JUN2.MAP AT 10,328 B" },
    { "1997-07-21", "WINDOWS CHRIS DOWN PRESS DISC",
      "FROGPSX.MWD (33,914,880 B); DISTINCT ARN1.MAP (64,952 B), CAV5.MAP (230,984 B), FOR3.MAP (95,216 B)" },
    { "1997-07-28", "PSX BUILD 17",
      "SLUS_005.06; MWI FILENAMES STRIPPED; FOR3.MAP UPDATED TO 115,084 B (30X30)" },
    { "1997-08-04", "PSX BUILD 21",
      "FROGPSX.MWD (16,027,648 B); CONTAINS FOR3 (115,084 B), JUN2 PROTO (194,684 B), JUN3 DRESSING ROOM (33,528 B)" },
    { "1997-08-27", "PSX BUILD 40 -> BUILD 70 / RETAIL",
      "ALTERNATE CREDITS.STR (9,846,784 B) IN BUILD 40; RETAIL NTSC BUILD 71 SHIPS 33 SP + 5 MP + ISLAND/QB" }
};
static const int k_timeline_count = (int)(sizeof(k_timeline) / sizeof(k_timeline[0]));

/* ============================================================================
 * State & Input Handling
 * ============================================================================ */
static int   s_open = 0;
static int   s_tab  = MUSEUM_TAB_GALLERY;
static int   s_gal_idx = 0;
static int   s_mdl_idx = 0;
static int   s_tl_scroll = 0;

static float s_mdl_yaw   = 0.55f;
static float s_mdl_pitch = 0.25f;
static float s_mdl_zoom  = 1.0f;
static int   s_mdl_autospin = 1;

static int   s_pending_map_id = -1;
static int   s_start_museum_tab = -1;
static int   s_museum_session = 0;
static int   s_museum_saved_inf_lives = 0;
static uint8_t s_prev_keys[SDL_NUM_SCANCODES];
static int   s_prev_inited = 0;

extern unsigned long Cheat_infinite_lives_toggle;

int FroggerWin32_IsMuseumSession(void) {
    return s_museum_session;
}

void FroggerWin32_SetMuseumSession(int active) {
    if (active) {
        if (!s_museum_session) {
            s_museum_saved_inf_lives = (int)Cheat_infinite_lives_toggle;
            Cheat_infinite_lives_toggle = 1;
        }
        s_museum_session = 1;
    } else {
        if (s_museum_session) {
            Cheat_infinite_lives_toggle = (unsigned long)s_museum_saved_inf_lives;
        }
        s_museum_session = 0;
    }
}

void FroggerWin32_RequestStartMuseumTab(int tab) {
    if (tab < 0 || tab >= MUSEUM_TAB_COUNT) tab = 0;
    s_start_museum_tab = tab;
}

int FroggerWin32_HasStartMuseumRequest(void) {
    return (s_start_museum_tab >= 0) ? 1 : 0;
}

int FroggerWin32_ConsumeStartMuseumTab(int* out_tab) {
    if (s_start_museum_tab < 0) return 0;
    if (out_tab) *out_tab = s_start_museum_tab;
    s_start_museum_tab = -1;
    return 1;
}

static int key_trig(const uint8_t* ks, SDL_Scancode sc) {
    return (ks[sc] && !s_prev_keys[sc]) ? 1 : 0;
}

void MuseumUI_Open(int start_tab) {
    s_open = 1;
    if (start_tab >= 0 && start_tab < MUSEUM_TAB_COUNT) s_tab = start_tab;
    else s_tab = MUSEUM_TAB_MAPS;
    s_pending_map_id = -1;
    const uint8_t* ks = SDL_GetKeyboardState(NULL);
    if (ks) {
        memcpy(s_prev_keys, ks, sizeof(s_prev_keys));
        s_prev_inited = 1;
    }
}

void MuseumUI_Close(void) {
    s_open = 0;
    MuseumGL_Shutdown();
    FroggerWin32_CloseRuinsVab();
}

int MuseumUI_IsOpen(void) {
    return s_open;
}

void MuseumUI_SetTab(int tab) {
    if (tab >= 0 && tab < MUSEUM_TAB_COUNT) s_tab = tab;
}

int FroggerWin32_ConsumeMuseumMapLaunch(int* out_map_id) {
    if (s_pending_map_id < 0) return 0;
    if (out_map_id) *out_map_id = s_pending_map_id;
    s_pending_map_id = -1;
    return 1;
}

int MuseumUI_Update(void) {
    if (!s_open) return 1;
    const uint8_t* ks = SDL_GetKeyboardState(NULL);
    if (!ks) return 0;
    if (!s_prev_inited) {
        memcpy(s_prev_keys, ks, sizeof(s_prev_keys));
        s_prev_inited = 1;
        return 0;
    }

    int ret = 0;
    int trig_back    = key_trig(ks, SDL_SCANCODE_ESCAPE) || key_trig(ks, SDL_SCANCODE_BACKSPACE);
    int trig_confirm = key_trig(ks, SDL_SCANCODE_RETURN) || key_trig(ks, SDL_SCANCODE_SPACE) || key_trig(ks, SDL_SCANCODE_KP_ENTER);
    int trig_up      = key_trig(ks, SDL_SCANCODE_UP)     || key_trig(ks, SDL_SCANCODE_W);
    int trig_down    = key_trig(ks, SDL_SCANCODE_DOWN)   || key_trig(ks, SDL_SCANCODE_S);
    int trig_left    = key_trig(ks, SDL_SCANCODE_LEFT)   || key_trig(ks, SDL_SCANCODE_A);
    int trig_right   = key_trig(ks, SDL_SCANCODE_RIGHT)  || key_trig(ks, SDL_SCANCODE_D);
    int trig_tab_l   = key_trig(ks, SDL_SCANCODE_Q);
    int trig_tab_r   = key_trig(ks, SDL_SCANCODE_E) || key_trig(ks, SDL_SCANCODE_TAB);

    /* Full mouse cursor support across all 4 Museum tabs */
    {
        float px = 36.0f, py = 20.0f, pw = UI_VIRT_W - 72.0f, ph = 472.0f;
        float tab_w = (pw - 48.0f) / (float)MUSEUM_TAB_COUNT;
        float ty = py + 44.0f;
        float cy = ty + 36.0f;
        float ch = ph - (cy - py) - 16.0f;
        if (UI_MouseRightClicked()) {
            UI_MouseConsumeClick();
            trig_back = 1;
        } else {
            int lclick = UI_MouseLeftClicked();
            if (lclick) {
                for (int i = 0; i < MUSEUM_TAB_COUNT; i++) {
                    float tx = px + 20.0f + (float)i * (tab_w + 4.0f);
                    if (UI_MouseHit(tx, ty, tab_w, 26.0f)) {
                        UI_MouseConsumeClick();
                        if (s_tab != i) {
                            s_tab = i;
                            FroggerWin32_PlayMenuHopSfx();
                        }
                        lclick = 0;
                        break;
                    }
                }
            }
            if (s_tab == MUSEUM_TAB_GALLERY && lclick) {
                float bx = px + 24.0f, by = cy + 4.0f, bw = pw - 48.0f, bh = ch - 96.0f;
                if (UI_MouseHit(bx, by, bw * 0.5f, bh)) {
                    UI_MouseConsumeClick(); trig_left = 1;
                } else if (UI_MouseHit(bx + bw * 0.5f, by, bw * 0.5f, bh)) {
                    UI_MouseConsumeClick(); trig_right = 1;
                }
            } else if (s_tab == MUSEUM_TAB_MODELS) {
                float lx = px + 20.0f, lw = 340.0f;
                for (int i = 0; i < k_model_count; i++) {
                    if (UI_MouseHit(lx, cy + (float)i * 32.0f, lw, 30.0f)) {
                        if (UI_MouseMoved() || lclick) s_mdl_idx = i;
                        if (lclick) { UI_MouseConsumeClick(); FroggerWin32_PlayMenuHopSfx(); }
                        break;
                    }
                }
                float vx = lx + lw + 16.0f, vw = (px + pw - 20.0f) - vx, vh = ch - 76.0f;
                if (UI_MouseLeftDown() && UI_MouseHit(vx, cy, vw, vh) && UI_MouseMoved()) {
                    s_mdl_yaw += UI_MouseDX() * 0.015f;
                    s_mdl_autospin = 0;
                }
            } else if (s_tab == MUSEUM_TAB_TIMELINE && lclick) {
                if (UI_MouseHit(px + 20.0f, cy, pw - 40.0f, ch * 0.5f)) {
                    UI_MouseConsumeClick(); trig_up = 1;
                } else if (UI_MouseHit(px + 20.0f, cy + ch * 0.5f, pw - 40.0f, ch * 0.5f)) {
                    UI_MouseConsumeClick(); trig_down = 1;
                }
            }
        }
    }

    if (trig_back) {
        FroggerWin32_PlayMenuHopSfx();
        ret = 1;
    } else if (trig_tab_l) {
        s_tab = (s_tab + MUSEUM_TAB_COUNT - 1) % MUSEUM_TAB_COUNT;
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig_tab_r) {
        s_tab = (s_tab + 1) % MUSEUM_TAB_COUNT;
        FroggerWin32_PlayMenuHopSfx();
    } else {
        switch (s_tab) {
            case MUSEUM_TAB_GALLERY:
                if (trig_up || trig_left) {
                    s_gal_idx = (s_gal_idx + k_gallery_count - 1) % k_gallery_count;
                    FroggerWin32_PlayMenuHopSfx();
                } else if (trig_down || trig_right) {
                    s_gal_idx = (s_gal_idx + 1) % k_gallery_count;
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;

            case MUSEUM_TAB_MODELS:
                if (trig_up) {
                    s_mdl_idx = (s_mdl_idx + k_model_count - 1) % k_model_count;
                    FroggerWin32_PlayMenuHopSfx();
                } else if (trig_down) {
                    s_mdl_idx = (s_mdl_idx + 1) % k_model_count;
                    FroggerWin32_PlayMenuHopSfx();
                } else if (trig_confirm) {
                    s_mdl_autospin = !s_mdl_autospin;
                    FroggerWin32_PlayMenuHopSfx();
                } else if (key_trig(ks, SDL_SCANCODE_R)) {
                    if (FroggerWin32_LoadRuinsVab()) {
                        FroggerWin32_PlayRuinsCue(k_models[s_mdl_idx].ruins_prog, 0, 60);
                        UI_ShowToast("PLAYING BUILD 01 RUINS VAB SAMPLE", 1.8);
                    }
                }
                if (ks[SDL_SCANCODE_LEFT] || ks[SDL_SCANCODE_A]) {
                    s_mdl_yaw -= 0.045f;
                    s_mdl_autospin = 0;
                }
                if (ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D]) {
                    s_mdl_yaw += 0.045f;
                    s_mdl_autospin = 0;
                }
                if (ks[SDL_SCANCODE_EQUALS] || ks[SDL_SCANCODE_KP_PLUS]) {
                    s_mdl_zoom += 0.025f;
                    if (s_mdl_zoom > 2.2f) s_mdl_zoom = 2.2f;
                }
                if (ks[SDL_SCANCODE_MINUS] || ks[SDL_SCANCODE_KP_MINUS]) {
                    s_mdl_zoom -= 0.025f;
                    if (s_mdl_zoom < 0.45f) s_mdl_zoom = 0.45f;
                }
                if (s_mdl_autospin) s_mdl_yaw += 0.015f;
                break;

            case MUSEUM_TAB_TIMELINE: {
                int max_scroll = k_timeline_count - 7;
                if (max_scroll < 0) max_scroll = 0;
                if (trig_up && s_tl_scroll > 0) {
                    s_tl_scroll--;
                    FroggerWin32_PlayMenuHopSfx();
                } else if (trig_down && s_tl_scroll < max_scroll) {
                    s_tl_scroll++;
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            }
            default:
                break;
        }
    }

    memcpy(s_prev_keys, ks, sizeof(s_prev_keys));
    return ret;
}

/* ============================================================================
 * Drawing
 * ============================================================================ */
static void draw_row_hl(float x, float y, float w, float h, int sel) {
    if (sel) {
        UI_DrawRect(x, y, w, h, UI_RGBA(32, 102, 74, 225));
        UI_DrawRect(x, y, 4.0f, h, UI_RGBA(255, 226, 72, 255));
        UI_DrawRect(x, y, w, 1.5f, UI_RGBA(255, 226, 72, 190));
        UI_DrawRect(x, y + h - 1.5f, w, 1.5f, UI_RGBA(255, 226, 72, 190));
    } else {
        UI_DrawRect(x, y, w, h, UI_RGBA(12, 34, 52, 165));
    }
}

void MuseumUI_Draw(void) {
    if (!s_open) return;

    float px = 36.0f, py = 20.0f, pw = UI_VIRT_W - 72.0f, ph = 472.0f;
    UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 244), UI_RGBA(246, 210, 62, 245));
    UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 12.0f, 1.95f, UI_RGBA(255, 228, 72, 255),
                        "BONUS & ARCHIVE MUSEUM");

    /* Tab bar (3 read-only archive tabs; playable prototype maps hidden in v1.0) */
    static const char* k_tab_names[MUSEUM_TAB_COUNT] = {
        "ARCHIVE GALLERY", "3D MODEL VIEWER", "DEV TIMELINE"
    };
    float tab_w = (pw - 48.0f) / (float)MUSEUM_TAB_COUNT;
    float ty = py + 44.0f;
    for (int i = 0; i < MUSEUM_TAB_COUNT; i++) {
        float tx = px + 20.0f + (float)i * (tab_w + 4.0f);
        int active = (i == s_tab);
        UI_DrawRect(tx, ty, tab_w, 26.0f,
                    active ? UI_RGBA(38, 126, 86, 245) : UI_RGBA(14, 38, 56, 210));
        UI_DrawRect(tx, ty + 24.0f, tab_w, 2.0f,
                    active ? UI_RGBA(255, 228, 72, 255) : UI_RGBA(66, 134, 118, 140));
        UI_DrawTextCentered(tx + tab_w * 0.5f, ty + 6.0f, 1.20f,
                            active ? UI_RGBA(255, 248, 180, 255) : UI_RGBA(165, 205, 200, 225),
                            k_tab_names[i]);
    }

    float cy = ty + 36.0f;
    float ch = ph - (cy - py) - 16.0f;

    if (s_tab == MUSEUM_TAB_GALLERY) {
        const GalleryEntry* g = &k_gallery[s_gal_idx];
        float bx = px + 24.0f, by = cy + 4.0f, bw = pw - 48.0f, bh = ch - 96.0f;
        UI_DrawRect(bx, by, bw, bh, UI_RGBA(5, 14, 24, 235));
        UI_Flush();
        int iw = 0, ih = 0;
        MuseumGL_DrawGallery(g->rel_path, bx + 6.0f, by + 6.0f, bw - 12.0f, bh - 12.0f, &iw, &ih);

        float iy = by + bh + 8.0f;
        char hdr[160];
        snprintf(hdr, sizeof(hdr), "[%d / %d]  %s  (%s)", s_gal_idx + 1, k_gallery_count, g->title, g->build_date);
        UI_DrawText(bx, iy, 1.28f, UI_RGBA(255, 234, 96, 255), hdr);
        char meta[192];
        snprintf(meta, sizeof(meta), "%s  -  %dx%d PNG", g->note, iw, ih);
        UI_DrawText(bx, iy + 22.0f, 1.08f, UI_RGBA(195, 230, 222, 240), meta);
        UI_DrawText(bx, iy + 44.0f, 0.98f, UI_RGBA(135, 185, 180, 225),
                    "ARCHIVE FMVS IN RESOURCES/PROTOTYPES: MILLOGO.STR (2.1MB), EARLY INTRO.STR (5.8-7.8MB),");
        UI_DrawText(bx, iy + 62.0f, 0.98f, UI_RGBA(135, 185, 180, 225),
                    "ALT CREDITS.STR (BUILD 40, 9.8MB), SONY PREVIEW TUNE.STR (38.1MB), FMVINTRO.MP4 (BUILD 01)");
        UI_DrawHintBar("Q/E/TAB: SWITCH TAB   LEFT/RIGHT/UP/DOWN: BROWSE GALLERY   ESC: BACK");
    } else if (s_tab == MUSEUM_TAB_MODELS) {
        float lx = px + 20.0f, lw = 340.0f;
        float ry = cy;
        for (int i = 0; i < k_model_count; i++) {
            int sel = (i == s_mdl_idx);
            draw_row_hl(lx, ry, lw, 30.0f, sel);
            UI_DrawText(lx + 12.0f, ry + 8.0f, 1.12f,
                        sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(195, 222, 218, 235),
                        k_models[i].name);
            ry += 32.0f;
        }
        float vx = lx + lw + 16.0f;
        float vw = (px + pw - 20.0f) - vx;
        float vh = ch - 76.0f;
        UI_DrawRect(vx, cy, vw, vh, UI_RGBA(6, 16, 28, 235));
        UI_Flush();
        int nv = 0, nt = 0;
        MuseumGL_DrawModelPreview(k_models[s_mdl_idx].rel_path,
                                  vx + 4.0f, cy + 4.0f, vw - 8.0f, vh - 8.0f,
                                  s_mdl_yaw, s_mdl_pitch, s_mdl_zoom, &nv, &nt);

        float iy = cy + vh + 8.0f;
        UI_DrawText(vx, iy, 1.22f, UI_RGBA(255, 234, 96, 255), k_models[s_mdl_idx].name);
        char stats[160];
        snprintf(stats, sizeof(stats), "%s  |  V:%d  T:%d  %.2fX",
                 k_models[s_mdl_idx].source, nv, nt, s_mdl_zoom);
        UI_DrawText(vx, iy + 22.0f, 0.96f, UI_RGBA(185, 225, 218, 235), stats);
        UI_DrawText(vx, iy + 42.0f, 0.94f, UI_RGBA(135, 215, 175, 235),
                    s_mdl_autospin ? "AUTO-SPIN: ON (ENTER)  |  R: BUILD 01 RUINS VAB"
                                   : "ORBIT: LEFT/RIGHT      |  R: BUILD 01 RUINS VAB");
        UI_DrawHintBar("Q/E/TAB: TAB   UP/DOWN: MODEL   LEFT/RIGHT: ORBIT   +/-: ZOOM   R: RUINS SFX   ESC: BACK");
    } else {
        /* Tab 4: Strictly Factual Dev Timeline */
        int visible = 7;
        float ry = cy + 2.0f;
        for (int row = 0; row < visible; row++) {
            int idx = s_tl_scroll + row;
            if (idx >= k_timeline_count) break;
            const TimelineEntry* t = &k_timeline[idx];
            UI_DrawRect(px + 20.0f, ry, pw - 40.0f, 48.0f,
                        (row & 1) ? UI_RGBA(12, 34, 52, 200) : UI_RGBA(16, 42, 62, 215));
            UI_DrawRect(px + 20.0f, ry, 4.0f, 48.0f, UI_RGBA(74, 214, 128, 220));
            char hdr[160];
            snprintf(hdr, sizeof(hdr), "%s  -  %s", t->date, t->build);
            UI_DrawText(px + 34.0f, ry + 6.0f, 1.22f, UI_RGBA(255, 234, 96, 255), hdr);
            UI_DrawText(px + 34.0f, ry + 26.0f, 1.00f, UI_RGBA(198, 228, 222, 235), t->facts);
            ry += 52.0f;
        }
        char scr[64];
        snprintf(scr, sizeof(scr), "SHOWING %d-%d OF %d VERIFIED BUILDS",
                 s_tl_scroll + 1,
                 (s_tl_scroll + visible < k_timeline_count) ? (s_tl_scroll + visible) : k_timeline_count,
                 k_timeline_count);
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, cy + visible * 52.0f + 8.0f, 1.02f,
                            UI_RGBA(140, 195, 185, 225), scr);
        UI_DrawHintBar("Q/E/TAB: SWITCH TAB   UP/DOWN: SCROLL TIMELINE   ESC: BACK");
    }
}
