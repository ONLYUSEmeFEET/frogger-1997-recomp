/*
 * Native PS1 CD-ROM XA-ADPCM Music Decoder + Optional Loose WAV OST Override.
 * Decodes L_TUNES1..5.STR (4-bit Stereo/Mono 37800/18900 Hz Mode2/2352 Form2 XA)
 * directly from the user-supplied PlayStation 1 .bin disc image into OpenAL-soft.
 * If an optional extracted WAV OST directory is configured and present, WAV overrides
 * take precedence; otherwise all music plays directly from the PS1 disc with zero extra files.
 */
#include "audio_xa_wav.h"
#include <AL/al.h>
#include <AL/alc.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define XA_NUM_FILES 5

typedef struct {
    uint32_t lba;
    uint32_t sectors;
    int      found;
} XaFileLoc;

static char      s_ost_root[512]  = "";
static char      s_disc_path[512] = "";
static XaFileLoc s_xa_locs[XA_NUM_FILES];
static int       s_xa_indexed     = 0;

static ALuint s_bgm_source        = 0;
static ALuint s_bgm_buffer        = 0;
static float  s_bgm_vol           = 0.7f;
static int    s_bgm_mute_override = 0;
static int    s_cur_file          = -1;
static int    s_cur_chan          = -1;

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

static int ieq_prefix(const char* name, size_t nlen, const char* target) {
    size_t tlen = strlen(target);
    if (nlen < tlen) return 0;
    for (size_t i = 0; i < tlen; i++) {
        if (toupper((unsigned char)name[i]) != toupper((unsigned char)target[i])) return 0;
    }
    return (nlen == tlen || name[tlen] == ';') ? 1 : 0;
}

void FroggerXA_SetRootDir(const char* ost_dir) {
    if (ost_dir && ost_dir[0]) {
        strncpy(s_ost_root, ost_dir, sizeof(s_ost_root) - 1);
        s_ost_root[sizeof(s_ost_root) - 1] = '\0';
    } else {
        s_ost_root[0] = '\0';
    }
}

void FroggerXA_SetDiscImage(const char* disc_path) {
    if (disc_path && disc_path[0]) {
        if (strcmp(s_disc_path, disc_path) != 0) {
            strncpy(s_disc_path, disc_path, sizeof(s_disc_path) - 1);
            s_disc_path[sizeof(s_disc_path) - 1] = '\0';
            memset(s_xa_locs, 0, sizeof(s_xa_locs));
            s_xa_indexed = 0;
            { extern void frogger_xa_reset_cdda(void); frogger_xa_reset_cdda(); }
        }
    } else {
        s_disc_path[0] = '\0';
        memset(s_xa_locs, 0, sizeof(s_xa_locs));
        s_xa_indexed = 0;
        { extern void frogger_xa_reset_cdda(void); frogger_xa_reset_cdda(); }
    }
}

void FroggerXA_Init(void) {
    if (alcGetCurrentContext() != NULL) {
        const char* hl = getenv("PSYX_HEADLESS");
        const char* mu = getenv("RECOMP_MUTE_AUDIO");
        const char* ta = getenv("FROGGER_TEST_AUDIO");
        if (((hl && hl[0] == '1') || (mu && mu[0] == '1')) && !(ta && ta[0] == '1')) {
            alListenerf(AL_GAIN, 0.0f);
        }
    }
    if (!s_bgm_source && alcGetCurrentContext() != NULL) {
        alGenSources(1, &s_bgm_source);
        alSourcei(s_bgm_source, AL_SOURCE_RELATIVE, AL_TRUE);
        alSource3f(s_bgm_source, AL_POSITION, 0.0f, 0.0f, 0.0f);
        alSourcef(s_bgm_source, AL_GAIN, s_bgm_mute_override ? 0.0f : s_bgm_vol);
    }
}

/* ============================================================================
 * Native PS1 ISO9660 + Mode2/2352 Form2 XA-ADPCM Decoder
 * ============================================================================ */
static void index_ps1_xa_files(FILE* f) {
    if (s_xa_indexed) return;
    s_xa_indexed = 1;
    memset(s_xa_locs, 0, sizeof(s_xa_locs));

    uint8_t sec[2048];
    if (seek64(f, (uint64_t)16 * 2352u + 24u) != 0) return;
    if (fread(sec, 1, 2048, f) != 2048) return;
    if (memcmp(sec, "\x01""CD001", 6) != 0) return;

    uint32_t root_lba  = u32le(sec + 156 + 2);
    uint32_t root_size = u32le(sec + 156 + 10);
    uint32_t root_secs = (root_size + 2047u) / 2048u;
    if (root_secs > 16u) root_secs = 16u;

    static const char* k_xa_names[XA_NUM_FILES] = {
        "L_TUNES1.STR",
        "L_TUNES2.STR",
        "L_TUNES3.STR",
        "L_TUNES4.STR",
        "L_TUNES5.STR"
    };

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
                for (int i = 0; i < XA_NUM_FILES; i++) {
                    if (!s_xa_locs[i].found && ieq_prefix(name, nlen, k_xa_names[i])) {
                        s_xa_locs[i].lba     = u32le(sec + pos + 2);
                        s_xa_locs[i].sectors = (u32le(sec + pos + 10) + 2047u) / 2048u;
                        s_xa_locs[i].found   = 1;
                    }
                }
            }
            pos += rlen;
        }
    }
}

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
    int om = *old_m, oom = *older_m;
    for (int su = 0; su < 8; su++) {
        uint8_t pm = grp[4 + su];
        int rm = pm & 0x0F; if (rm > 12) rm = 9;
        int sm = 12 - rm;
        int fm = (pm >> 4) & 0x03;
        int byte_ofs = su >> 1;
        int hi_nib   = su & 1;

        for (int s = 0; s < 28; s++) {
            uint8_t b = data[s * 4 + byte_ofs];
            int nm = hi_nib ? ((int)((int8_t)(b & 0xF0u)) >> 4)
                            : ((int)((int8_t)((b & 0x0Fu) << 4)) >> 4);
            int vm = (nm << sm) + ((om * k_pos[fm] + oom * k_neg[fm] + 32) >> 6);
            vm = clamp_s16(vm);
            oom = om; om = vm;
            *dst++ = (int16_t)vm;
        }
    }
    *old_m = om; *older_m = oom;
}

static ALuint load_xa_from_disc_to_al(int file_id, int channel) {
    if (file_id < 0 || file_id >= XA_NUM_FILES || channel < 0 || channel > 31) return 0;
    if (!s_disc_path[0]) return 0;

    FILE* f = fopen(s_disc_path, "rb");
    if (!f) return 0;

    index_ps1_xa_files(f);
    if (!s_xa_locs[file_id].found || s_xa_locs[file_id].sectors == 0) {
        fclose(f);
        return 0;
    }

    uint32_t lba   = s_xa_locs[file_id].lba;
    uint32_t nsecs = s_xa_locs[file_id].sectors;

    /* Probe fast 8-way interleave stride (Frogger L_TUNES1..5 use ch 0..6 + 1 null sector). */
    uint32_t stride = 1u;
    uint32_t start  = 0u;
    uint8_t  sec[2352];
    if ((uint32_t)channel < nsecs &&
        seek64(f, (uint64_t)(lba + (uint32_t)channel) * 2352u) == 0 &&
        fread(sec, 1, 2352, f) == 2352 &&
        (sec[18] & 0x24u) == 0x24u &&
        (int)sec[17] == channel) {
        start  = (uint32_t)channel;
        stride = 8u;
    }

    uint32_t max_aud_secs = (stride == 8u) ? ((nsecs - start + 7u) / 8u) : ((nsecs + 7u) / 8u + 64u);
    if (max_aud_secs > 8192u) max_aud_secs = 8192u;

    /* Each Form2 audio sector holds 18 groups * 4*28 = 2016 stereo frames (4032 int16 samples). */
    size_t cap_samples = (size_t)max_aud_secs * 18u * 8u * 28u;
    int16_t* pcm = (int16_t*)malloc(cap_samples * sizeof(int16_t));
    if (!pcm) {
        fclose(f);
        return 0;
    }

    size_t written_samples = 0;
    int sample_rate = 37800;
    int is_stereo   = 1;
    int got_header  = 0;
    int old_l = 0, older_l = 0, old_r = 0, older_r = 0;

    for (uint32_t s = start; s < nsecs; s += stride) {
        if (seek64(f, (uint64_t)(lba + s) * 2352u) != 0) break;
        if (fread(sec, 1, 2352, f) != 2352) break;

        uint8_t ch = sec[17];
        uint8_t sm = sec[18];
        uint8_t ci = sec[19];

        if ((sm & 0x24u) != 0x24u || (int)ch != channel) {
            if (stride == 8u) {
                /* Fallback if interleave shifts mid-file */
                continue;
            }
            continue;
        }

        if (!got_header) {
            is_stereo   = (ci & 0x01u) ? 1 : 0;
            sample_rate = (ci & 0x04u) ? 18900 : 37800;
            got_header  = 1;
        }

        /* 4-bit ADPCM (all Frogger retail XA tracks use 4-bit) */
        if ((ci & 0x10u) == 0u) {
            size_t need = 18u * 8u * 28u;
            if (written_samples + need > cap_samples) {
                size_t new_cap = cap_samples + need * 128u;
                int16_t* np = (int16_t*)realloc(pcm, new_cap * sizeof(int16_t));
                if (!np) break;
                pcm = np;
                cap_samples = new_cap;
            }
            for (int g = 0; g < 18; g++) {
                const uint8_t* grp = sec + 24 + g * 128;
                if (is_stereo) {
                    decode_xa_group_4bit_stereo(grp, pcm + written_samples,
                                                &old_l, &older_l, &old_r, &older_r);
                    written_samples += 4u * 28u * 2u;
                } else {
                    decode_xa_group_4bit_mono(grp, pcm + written_samples,
                                              &old_l, &older_l);
                    written_samples += 8u * 28u;
                }
            }
        }

        if (sm & 0x80u) break; /* EOF */
    }
    fclose(f);

    ALuint albuf = 0;
    if (written_samples > 0 && got_header) {
        int ch = is_stereo ? 2 : 1;
        size_t total_frames = written_samples / (size_t)ch;
        /* Trim long PS1 XA interleave trailing silence (up to 22s) down to a crisp 0.35s breath */
        size_t last_audible = 0;
        for (size_t fi = total_frames; fi > 0; fi--) {
            size_t base = (fi - 1) * (size_t)ch;
            int audible = 0;
            for (int c = 0; c < ch; c++) {
                int v = pcm[base + (size_t)c];
                if (v > 64 || v < -64) { audible = 1; break; }
            }
            if (audible) { last_audible = fi; break; }
        }
        if (last_audible > 0) {
            size_t tail_frames = (size_t)((sample_rate * 35) / 100);
            size_t trimmed_frames = last_audible + tail_frames;
            if (trimmed_frames < total_frames) {
                written_samples = trimmed_frames * (size_t)ch;
            }
        }
        alGenBuffers(1, &albuf);
        alBufferData(albuf,
                     is_stereo ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16,
                     pcm,
                     (ALsizei)(written_samples * sizeof(int16_t)),
                     (ALsizei)sample_rate);
    }
    free(pcm);
    return albuf;
}

/* ============================================================================
 * Optional Loose WAV OST Override (ost_dir)
 * ============================================================================ */
static int find_track_wav(int file_id, int channel, char* out_path, size_t out_sz) {
    if (!s_ost_root[0]) return 0;
#ifdef _WIN32
    char pattern[640];
    snprintf(pattern, sizeof(pattern), "%s\\LTUNES%d\\L_TUNES%d[%d]*.wav",
             s_ost_root, file_id + 1, file_id + 1, channel);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        snprintf(out_path, out_sz, "%s\\LTUNES%d\\%s",
                 s_ost_root, file_id + 1, fd.cFileName);
        FindClose(h);
        return 1;
    }
#else
    (void)file_id; (void)channel; (void)out_path; (void)out_sz;
#endif
    return 0;
}

static ALuint load_wav_to_al(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz < 44) { fclose(f); return 0; }

    uint8_t* buf = (uint8_t*)malloc((size_t)fsz);
    if (!buf) { fclose(f); return 0; }
    if (fread(buf, 1, (size_t)fsz, f) != (size_t)fsz) {
        free(buf); fclose(f); return 0;
    }
    fclose(f);

    if (memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) {
        free(buf); return 0;
    }

    uint16_t channels = 0, bps = 0;
    uint32_t sample_rate = 0;
    const uint8_t* pcm_ptr = NULL;
    uint32_t pcm_size = 0;

    long pos = 12;
    while (pos + 8 <= fsz) {
        uint32_t csz = u32le(buf + pos + 4);
        if (memcmp(buf + pos, "fmt ", 4) == 0 && pos + 8 + 16 <= fsz) {
            channels    = u16le(buf + pos + 10);
            sample_rate = u32le(buf + pos + 12);
            bps         = u16le(buf + pos + 22);
        } else if (memcmp(buf + pos, "data", 4) == 0) {
            pcm_ptr  = buf + pos + 8;
            pcm_size = csz;
            if (pos + 8 + (long)pcm_size > fsz) pcm_size = (uint32_t)(fsz - (pos + 8));
        }
        pos += 8 + (long)csz + ((csz & 1) ? 1 : 0);
    }

    ALenum fmt = 0;
    if (channels == 1 && bps == 16) fmt = AL_FORMAT_MONO16;
    else if (channels == 2 && bps == 16) fmt = AL_FORMAT_STEREO16;
    else if (channels == 1 && bps == 8)  fmt = AL_FORMAT_MONO8;
    else if (channels == 2 && bps == 8)  fmt = AL_FORMAT_STEREO8;

    ALuint albuf = 0;
    if (fmt && pcm_ptr && pcm_size > 0 && sample_rate > 0) {
        uint32_t upload_size = pcm_size;
        if (bps == 16 && (channels == 1 || channels == 2)) {
            const int16_t* s16 = (const int16_t*)pcm_ptr;
            size_t frame_bytes = (size_t)channels * 2u;
            size_t total_frames = pcm_size / frame_bytes;
            size_t last_audible = 0;
            for (size_t fi = total_frames; fi > 0; fi--) {
                size_t base = (fi - 1) * (size_t)channels;
                int audible = 0;
                for (int c = 0; c < (int)channels; c++) {
                    int v = s16[base + (size_t)c];
                    if (v > 64 || v < -64) { audible = 1; break; }
                }
                if (audible) { last_audible = fi; break; }
            }
            if (last_audible > 0) {
                size_t tail_frames = (size_t)((sample_rate * 35u) / 100u);
                size_t trimmed_frames = last_audible + tail_frames;
                if (trimmed_frames < total_frames) {
                    upload_size = (uint32_t)(trimmed_frames * frame_bytes);
                }
            }
        }
        alGenBuffers(1, &albuf);
        alBufferData(albuf, fmt, pcm_ptr, (ALsizei)upload_size, (ALsizei)sample_rate);
    }
    free(buf);
    return albuf;
}

/* ============================================================================
 * 1997 PC Red Book CD-DA Track Loader (.bin + companion .cue)
 * ============================================================================ */
typedef struct {
    int      valid;
    uint32_t start_lba;
    uint32_t end_lba;
} PcCddaTrack;

static PcCddaTrack s_cdda_tracks[64];
static int         s_cdda_indexed = 0;

void frogger_xa_reset_cdda(void) {
    memset(s_cdda_tracks, 0, sizeof(s_cdda_tracks));
    s_cdda_indexed = 0;
}

static void index_pc_cdda_cue(void) {
    if (s_cdda_indexed) return;
    s_cdda_indexed = 1;
    memset(s_cdda_tracks, 0, sizeof(s_cdda_tracks));
    if (!s_disc_path[0]) return;

    char cue_path[520];
    strncpy(cue_path, s_disc_path, sizeof(cue_path) - 1);
    cue_path[sizeof(cue_path) - 1] = '\0';
    char* dot = strrchr(cue_path, '.');
    if (dot && (size_t)(dot - cue_path) + 5u < sizeof(cue_path)) {
        strcpy(dot, ".cue");
    } else {
        return;
    }

    FILE* fc = fopen(cue_path, "r");
    if (!fc && dot) {
        strcpy(dot, ".CUE");
        fc = fopen(cue_path, "r");
    }
    if (!fc) {
        fprintf(stderr, "[FroggerXA] PC .cue sheet not found next to '%s'; CD-DA music disabled.\n", s_disc_path);
        return;
    }

    /* Get total .bin sector count for final track length */
    uint32_t total_lba = 0;
    FILE* fb = fopen(s_disc_path, "rb");
    if (fb) {
        if (_fseeki64(fb, 0, SEEK_END) == 0) {
            int64_t fsz = _ftelli64(fb);
            if (fsz > 0) total_lba = (uint32_t)(fsz / 2352LL);
        }
        fclose(fb);
    }

    char line[256];
    int cur_track = -1;
    int cur_is_audio = 0;
    int prev_track = -1;
    while (fgets(line, sizeof(line), fc)) {
        int tnum = 0;
        char ttype[32] = { 0 };
        if (sscanf(line, " TRACK %d %31s", &tnum, ttype) == 2) {
            cur_track = (tnum >= 1 && tnum < 64) ? tnum : -1;
            cur_is_audio = (_stricmp(ttype, "AUDIO") == 0);
            continue;
        }
        int idx_num = 0, mm = 0, ss = 0, ff = 0;
        if (cur_track >= 0 && sscanf(line, " INDEX %d %d:%d:%d", &idx_num, &mm, &ss, &ff) == 4 && idx_num == 1) {
            uint32_t lba = (uint32_t)((mm * 60 + ss) * 75 + ff);
            if (prev_track >= 0 && s_cdda_tracks[prev_track].valid && lba > s_cdda_tracks[prev_track].start_lba) {
                s_cdda_tracks[prev_track].end_lba = lba;
            }
            if (cur_is_audio) {
                s_cdda_tracks[cur_track].valid = 1;
                s_cdda_tracks[cur_track].start_lba = lba;
                s_cdda_tracks[cur_track].end_lba = total_lba;
                prev_track = cur_track;
            }
        }
    }
    fclose(fc);
}

static int map_ps1_xa_to_pc_cdda_track(int file_id, int channel) {
    /* Exact PC v3.0e CD-DA track mapping verified against frogger-pc-decomp:
     * u43fbc0.c:2323 (Game Over = Track 22), u43e580.c:141 (Zone Complete = theme + 22 -> Tracks 23..32). */
    static const int k_map[5][7] = {
        /* L_TUNES1 */ { 18,  9,  2, 21, 16,  3, 20 },
        /* L_TUNES2 */ { 14, 12,  4, 10, 17,  8,  5 },
        /* L_TUNES3 */ { 11,  6, 19, 15,  7, 13, 13 },
        /* L_TUNES4 */ { 23, 24, 25, 26, 27, 28, 29 },
        /* L_TUNES5 */ { 30, 31, 32, 22, 31, 30, 31 }
    };
    if (file_id < 0 || file_id >= 5 || channel < 0 || channel >= 7) return -1;
    return k_map[file_id][channel];
}

static ALuint load_cdda_from_pc_disc_to_al(int file_id, int channel) {
    index_pc_cdda_cue();
    int tnum = map_ps1_xa_to_pc_cdda_track(file_id, channel);
    if (tnum < 2 || tnum >= 64 || !s_cdda_tracks[tnum].valid) return 0;

    uint32_t start_lba = s_cdda_tracks[tnum].start_lba;
    uint32_t end_lba   = s_cdda_tracks[tnum].end_lba;
    if (end_lba <= start_lba) return 0;

    uint32_t nsec = end_lba - start_lba;
    if (nsec > 18000u) nsec = 18000u; /* cap at 4 minutes */
    size_t nbytes = (size_t)nsec * 2352u;

    FILE* f = fopen(s_disc_path, "rb");
    if (!f) return 0;
    if (_fseeki64(f, (int64_t)start_lba * 2352LL, SEEK_SET) != 0) {
        fclose(f);
        return 0;
    }

    uint8_t* pcm = (uint8_t*)malloc(nbytes);
    if (!pcm) { fclose(f); return 0; }
    size_t got = fread(pcm, 1, nbytes, f);
    fclose(f);
    if (got < 2352u) { free(pcm); return 0; }

    /* Trim trailing CD-DA pregap silence for seamless looping */
    size_t total_frames = got / 4u;
    const int16_t* s16 = (const int16_t*)pcm;
    size_t last_audible = 0;
    for (size_t fi = total_frames; fi > 0; fi--) {
        int l = s16[(fi - 1) * 2u];
        int r = s16[(fi - 1) * 2u + 1u];
        if (l > 64 || l < -64 || r > 64 || r < -64) { last_audible = fi; break; }
    }
    size_t upload_bytes = got & ~(size_t)3u;
    if (last_audible > 0) {
        size_t trimmed = last_audible + (44100u * 35u) / 100u;
        if (trimmed < total_frames) upload_bytes = trimmed * 4u;
    }
    upload_bytes &= ~(size_t)3u;
    if (upload_bytes == 0) { free(pcm); return 0; }

    ALuint albuf = 0;
    alGenBuffers(1, &albuf);
    alBufferData(albuf, AL_FORMAT_STEREO16, pcm, (ALsizei)upload_bytes, 44100);
    free(pcm);
    return albuf;
}

void FroggerXA_Play(int file_id, int channel, int loop) {
    FroggerXA_Init();
    if (!s_bgm_source) return;
    if (file_id == s_cur_file && channel == s_cur_chan && FroggerXA_IsPlaying()) return;

    FroggerXA_Stop();

    char path[640];
    if (find_track_wav(file_id, channel, path, sizeof(path))) {
        s_bgm_buffer = load_wav_to_al(path);
    }
    if (!s_bgm_buffer) {
        extern int FroggerWin32_IsPcDisc(void);
        if (FroggerWin32_IsPcDisc()) {
            s_bgm_buffer = load_cdda_from_pc_disc_to_al(file_id, channel);
        } else {
            s_bgm_buffer = load_xa_from_disc_to_al(file_id, channel);
        }
    }
    if (!s_bgm_buffer) {
        fprintf(stderr, "[FroggerXA] Unable to decode XA track file=%d ch=%d from disc or ost_dir\n",
                file_id, channel);
        return;
    }

    alSourcei(s_bgm_source, AL_BUFFER, (ALint)s_bgm_buffer);
    alSourcei(s_bgm_source, AL_LOOPING, loop ? AL_TRUE : AL_FALSE);
    alSourcef(s_bgm_source, AL_GAIN, s_bgm_mute_override ? 0.0f : s_bgm_vol);
    alSourcePlay(s_bgm_source);
    s_cur_file = file_id;
    s_cur_chan = channel;
}

void FroggerXA_Pause(void) {
    if (s_bgm_source) alSourcePause(s_bgm_source);
}

void FroggerXA_Resume(void) {
    if (s_bgm_source) {
        ALint st = AL_STOPPED;
        alGetSourcei(s_bgm_source, AL_SOURCE_STATE, &st);
        if (st == AL_PAUSED) alSourcePlay(s_bgm_source);
    }
}

void FroggerXA_Stop(void) {
    if (s_bgm_source) {
        alSourceStop(s_bgm_source);
        alSourcei(s_bgm_source, AL_BUFFER, 0);
    }
    if (s_bgm_buffer) {
        alDeleteBuffers(1, &s_bgm_buffer);
        s_bgm_buffer = 0;
    }
    s_cur_file = -1;
    s_cur_chan = -1;
}

void FroggerXA_SetVolume(int vol_0_to_127) {
    if (vol_0_to_127 < 0) vol_0_to_127 = 0;
    if (vol_0_to_127 > 127) vol_0_to_127 = 127;
    s_bgm_vol = (float)vol_0_to_127 / 127.0f;
    if (s_bgm_source) alSourcef(s_bgm_source, AL_GAIN, s_bgm_mute_override ? 0.0f : s_bgm_vol);
}

void FroggerXA_SetMuteOverride(int mute) {
    s_bgm_mute_override = mute ? 1 : 0;
    if (s_bgm_source) alSourcef(s_bgm_source, AL_GAIN, s_bgm_mute_override ? 0.0f : s_bgm_vol);
}

int FroggerXA_IsPlaying(void) {
    if (!s_bgm_source) return 0;
    ALint st = AL_STOPPED;
    alGetSourcei(s_bgm_source, AL_SOURCE_STATE, &st);
    return (st == AL_PLAYING) ? 1 : 0;
}

void FroggerXA_Shutdown(void) {
    FroggerXA_Stop();
    if (s_bgm_source) {
        alDeleteSources(1, &s_bgm_source);
        s_bgm_source = 0;
    }
}
