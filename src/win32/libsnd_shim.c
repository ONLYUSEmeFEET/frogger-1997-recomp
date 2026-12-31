/*
 * Psy-Q libsnd VAB/ADPCM SFX Engine on OpenAL-soft for Frogger (1997)
 * Parses PS1 .VH (VAB Header) + .VB (SPU ADPCM sample body) and plays up to 24 hardware voices.
 */
#include "libsnd.h"
#include <AL/al.h>
#include <AL/alc.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_VABS      16
#define MAX_VOICES    24
#define MAX_VAGS      256
#define MAX_PROGS     128
#define TONES_PER_PRG 16

typedef struct {
    int       in_use;
    int       num_progs;
    int       num_tones;
    int       num_vags;
    ProgAtr   progs[MAX_PROGS];
    VagAtr    tones[MAX_PROGS][TONES_PER_PRG];
    int       has_tone[MAX_PROGS][TONES_PER_PRG];
    uint32_t  vag_sizes[MAX_VAGS];
    ALuint    al_buffers[MAX_VAGS];
    int       vag_loops[MAX_VAGS];
    int       is_pc_pcm;
    uint32_t  pc_offsets[MAX_VAGS];
    uint32_t  pc_rates[MAX_VAGS];
    uint16_t  pc_channels[MAX_VAGS];
    uint16_t  pc_bits[MAX_VAGS];
} VabBank;

typedef struct {
    ALuint    source;
    int       vabid;
    int       prog;
    int       tone;
    int       note;
    int       fine;
    int       active;
} VoiceState;

static ALCdevice*  s_al_device  = NULL;
static ALCcontext* s_al_context = NULL;
static int         s_owns_al    = 0;
static int         s_inited     = 0;
static float       s_master_vol = 1.0f;

static VabBank     s_vabs[MAX_VABS];
static VoiceState  s_voices[MAX_VOICES];

/* Standard Sony PS1 SPU ADPCM filter coefficients (fixed point / 64) */
static const double s_adpcm_f0[5] = { 0.0, 60.0 / 64.0, 115.0 / 64.0, 98.0 / 64.0, 122.0 / 64.0 };
static const double s_adpcm_f1[5] = { 0.0, 0.0, -52.0 / 64.0, -55.0 / 64.0, -60.0 / 64.0 };

static uint16_t rd16(const uint8_t* p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t rd32(const uint8_t* p) {
    return (uint32_t)(p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static void ensure_al_context(void) {
    if (s_inited) return;
    s_inited = 1;

    /* Reuse PsyCross OpenAL context if already active, else create one */
    if (alcGetCurrentContext() == NULL) {
        s_al_device = alcOpenDevice(NULL);
        if (s_al_device) {
            s_al_context = alcCreateContext(s_al_device, NULL);
            if (s_al_context) {
                alcMakeContextCurrent(s_al_context);
                s_owns_al = 1;
            }
        }
    }

    if (alcGetCurrentContext() != NULL) {
        const char* hl = getenv("PSYX_HEADLESS");
        const char* mu = getenv("RECOMP_MUTE_AUDIO");
        const char* ta = getenv("FROGGER_TEST_AUDIO");
        if (((hl && hl[0] == '1') || (mu && mu[0] == '1')) && !(ta && ta[0] == '1')) {
            alListenerf(AL_GAIN, 0.0f);
        }
        for (int i = 0; i < MAX_VOICES; i++) {
            alGenSources(1, &s_voices[i].source);
            s_voices[i].active = 0;
            s_voices[i].vabid  = -1;
        }
    }
}

static int16_t* decode_spu_adpcm(const uint8_t* src, uint32_t byte_len, uint32_t* out_samples, int* out_loop) {
    uint32_t blocks = byte_len / 16;
    if (blocks == 0) {
        *out_samples = 0;
        *out_loop = 0;
        return NULL;
    }

    int16_t* pcm = (int16_t*)malloc(blocks * 28 * sizeof(int16_t));
    if (!pcm) {
        *out_samples = 0;
        *out_loop = 0;
        return NULL;
    }

    double s1 = 0.0, s2 = 0.0;
    uint32_t n = 0;
    int loop_flag = 0;

    for (uint32_t b = 0; b < blocks; b++) {
        const uint8_t* blk = src + b * 16;
        int shift  = blk[0] & 0x0F;
        int filter = (blk[0] >> 4) & 0x07;
        uint8_t flags = blk[1];
        if (shift > 12) shift = 9;
        if (filter > 4) filter = 0;
        if (flags & 0x02) loop_flag = 1;

        double f0 = s_adpcm_f0[filter];
        double f1 = s_adpcm_f1[filter];

        for (int i = 0; i < 14; i++) {
            uint8_t byte = blk[2 + i];
            int nibs[2] = { (int)(byte & 0x0F), (int)((byte >> 4) & 0x0F) };
            for (int k = 0; k < 2; k++) {
                int v = nibs[k];
                if (v >= 8) v -= 16;
                double sample = (double)(v << (12 - shift)) + s1 * f0 + s2 * f1;
                if (sample > 32767.0) sample = 32767.0;
                if (sample < -32768.0) sample = -32768.0;
                s2 = s1;
                s1 = sample;
                pcm[n++] = (int16_t)sample;
            }
        }
        if (flags & 0x01) {
            /* End of sample block */
            break;
        }
    }

    *out_samples = n;
    *out_loop = loop_flag;
    return pcm;
}

static float calc_pitch_ratio(int note, int fine, int center, int shift) {
    /* PS1 VAB pitch: 44100 Hz at center note; semitones = (note - center) + (fine - shift)/128.0 */
    double semi = (double)(note - center) + ((double)(fine - shift) / 128.0);
    double ratio = pow(2.0, semi / 12.0);
    if (ratio < 0.05) ratio = 0.05;
    if (ratio > 8.0)  ratio = 8.0;
    return (float)ratio;
}

static void apply_voice_vol(int vc, short voll, short volr) {
    if (vc < 0 || vc >= MAX_VOICES || !s_voices[vc].source) return;
    float l = (float)(voll < 0 ? 0 : (voll > 127 ? 127 : voll)) / 127.0f;
    float r = (float)(volr < 0 ? 0 : (volr > 127 ? 127 : volr)) / 127.0f;
    float gain = (l > r ? l : r) * s_master_vol;
    float pan  = (l + r > 0.001f) ? ((r - l) / (l + r)) : 0.0f;
    alSourcef(s_voices[vc].source, AL_GAIN, gain);
    alSource3f(s_voices[vc].source, AL_POSITION, pan * 0.6f, 0.0f, -1.0f);
    alSourcei(s_voices[vc].source, AL_SOURCE_RELATIVE, AL_TRUE);
}

void SsInit(void) {
    ensure_al_context();
}

void SsStart(void) {
    ensure_al_context();
}

void SsSetTickMode(long tick_mode) { (void)tick_mode; }

void SsSetMVol(short voll, short volr) {
    int m = (voll + volr) / 2;
    if (m < 0) m = 0;
    if (m > 127) m = 127;
    s_master_vol = (float)m / 127.0f;
}

void SsSetSerialAttr(char s_num, char attr, char mode) {
    (void)s_num; (void)attr; (void)mode;
}

void SsSetSerialVol(char s_num, short voll, short volr) {
    (void)s_num; (void)voll; (void)volr;
}

short SsVabOpenHead(u_char* addr, short vabid) {
    ensure_al_context();
    if (!addr) return -1;

    int slot = vabid;
    if (slot < 0) {
        for (int i = 0; i < MAX_VABS; i++) {
            if (!s_vabs[i].in_use) { slot = i; break; }
        }
    }
    if (slot < 0 || slot >= MAX_VABS) return -1;

    VabBank* vb = &s_vabs[slot];
    if (vb->in_use) {
        SsVabClose((short)slot);
    }
    memset(vb, 0, sizeof(*vb));
    vb->in_use = 1;

    /* Check for 1997 PC .VH (uint32 count == 174, 28-byte PCM descriptors) vs PS1 VAB ('pBAV') */
    const uint8_t* p = (const uint8_t*)addr;
    if (memcmp(p, "pBAV", 4) != 0 && rd32(p) == 174u) {
        extern long MRGetResourceIDFromAddress(unsigned long* addr);
        extern unsigned long MRGetResourceSize(unsigned long res_id);
        long res_id = MRGetResourceIDFromAddress((unsigned long*)addr);
        uint32_t vh_size = (res_id >= 0) ? (uint32_t)MRGetResourceSize((unsigned long)res_id) : (4u + 174u * 28u);
        uint32_t count = rd32(p);
        if (count > 174u) count = 174u;
        if (vh_size < 4u + count * 28u) {
            count = (vh_size > 4u) ? ((vh_size - 4u) / 28u) : 0u;
        }

        vb->is_pc_pcm = 1;
        int active = 0;
        for (uint32_t i = 0; i < count && active < MAX_PROGS && (active + 1) < MAX_VAGS; i++) {
            const uint8_t* e = p + 4u + i * 28u;
            uint32_t flag = rd32(e + 0);
            uint32_t off  = rd32(e + 4);
            uint32_t sz   = rd32(e + 8);
            uint32_t ch   = rd32(e + 16);
            uint32_t rate = rd32(e + 20);
            uint32_t bits = rd32(e + 24);
            if (flag == 0 || sz == 0) continue;
            if (rate == 0) rate = 11025u;
            if (ch == 0 || ch > 2u) ch = 1u;
            if (bits != 8u && bits != 16u) bits = 16u;

            int vag_idx = active + 1;
            vb->progs[active].tones = 1;
            vb->progs[active].mvol  = 127;
            vb->progs[active].mpan  = 64;

            /* PS1 VAB pitch convention: 11025 Hz = center 60, 22050 Hz = center 72, 44100 Hz = center 84.
             * OpenAL plays the buffer at its native rate, so matching center to rate keeps 22050 Hz
             * jingles (MUSIC_TARGET_COMPLETE, LEVEL_COMPLETE, TIMEOUT, CLOCK_TICK/TOCK, EXTRA_LIFE) at 1:1 pitch. */
            int pc_center = (rate >= 36000u) ? 84 : (rate >= 18000u) ? 72 : 60;
            vb->tones[active][0].vol    = 127;
            vb->tones[active][0].pan    = 64;
            vb->tones[active][0].center = (uint8_t)pc_center;
            vb->tones[active][0].shift  = 0;
            vb->tones[active][0].min    = 0;
            vb->tones[active][0].max    = 127;
            vb->tones[active][0].vag    = (short)vag_idx;
            vb->has_tone[active][0]     = 1;

            vb->pc_offsets[vag_idx]  = off;
            vb->vag_sizes[vag_idx]   = sz;
            vb->pc_rates[vag_idx]    = rate;
            vb->pc_channels[vag_idx] = (uint16_t)ch;
            vb->pc_bits[vag_idx]     = (uint16_t)bits;
            active++;
        }
        vb->num_progs = active;
        vb->num_tones = active;
        vb->num_vags  = active;
        return (short)slot;
    }

    /* VAB header is 32 bytes: magic "pBAV" (0x56414270 LE) */
    uint16_t num_progs = rd16(p + 18);
    uint16_t num_tones = rd16(p + 20);
    uint16_t num_vags  = rd16(p + 22);
    if (num_progs > MAX_PROGS) num_progs = MAX_PROGS;
    if (num_vags >= MAX_VAGS)  num_vags  = MAX_VAGS - 1;
    vb->num_progs = num_progs;
    vb->num_tones = num_tones;
    vb->num_vags  = num_vags;

    /* Program attribute table: 128 entries x 16 bytes at offset 32 */
    const uint8_t* prog_base = p + 32;
    for (int i = 0; i < MAX_PROGS; i++) {
        memcpy(&vb->progs[i], prog_base + i * 16, sizeof(ProgAtr));
    }

    /* Tone attribute table: num_progs entries x 16 tones x 32 bytes at offset 32 + 2048 = 2080 */
    const uint8_t* tone_base = prog_base + 128 * 16;
    int prog_idx_cursor = 0;
    for (int i = 0; i < MAX_PROGS && prog_idx_cursor < num_progs; i++) {
        if (vb->progs[i].tones > 0) {
            const uint8_t* tb = tone_base + prog_idx_cursor * (16 * 32);
            for (int t = 0; t < TONES_PER_PRG; t++) {
                memcpy(&vb->tones[i][t], tb + t * 32, sizeof(VagAtr));
                vb->has_tone[i][t] = 1;
            }
            prog_idx_cursor++;
        }
    }

    /* VAG offset table: 256 uint16_t entries (size / 8) right after tone table */
    const uint8_t* vag_tbl = tone_base + num_progs * (16 * 32);
    for (int v = 0; v < MAX_VAGS; v++) {
        vb->vag_sizes[v] = (uint32_t)rd16(vag_tbl + v * 2) * 8u;
    }

    return (short)slot;
}

short SsVabTransBody(u_char* addr, short vabid) {
    ensure_al_context();
    if (!addr || vabid < 0 || vabid >= MAX_VABS || !s_vabs[vabid].in_use) return -1;
    if (!alcGetCurrentContext()) return vabid;

    VabBank* vb = &s_vabs[vabid];
    const uint8_t* cur = (const uint8_t*)addr;

    if (vb->is_pc_pcm) {
        extern long MRGetResourceIDFromAddress(unsigned long* addr);
        extern unsigned long MRGetResourceSize(unsigned long res_id);
        long res_id = MRGetResourceIDFromAddress((unsigned long*)addr);
        uint32_t vb_size = (res_id >= 0) ? (uint32_t)MRGetResourceSize((unsigned long)res_id) : 0x7FFFFFFFu;
        for (int v = 1; v <= vb->num_vags && v < MAX_VAGS; v++) {
            uint32_t off = vb->pc_offsets[v];
            uint32_t sz  = vb->vag_sizes[v];
            if (sz == 0 || off >= vb_size) continue;
            if (sz > vb_size - off) sz = vb_size - off;
            uint32_t frame_bytes = (uint32_t)vb->pc_channels[v] * (uint32_t)(vb->pc_bits[v] / 8u);
            if (frame_bytes > 0u) sz -= (sz % frame_bytes);
            if (sz == 0u) continue;
            ALenum fmt = AL_FORMAT_MONO16;
            if (vb->pc_channels[v] == 2 && vb->pc_bits[v] == 16) fmt = AL_FORMAT_STEREO16;
            else if (vb->pc_channels[v] == 1 && vb->pc_bits[v] == 8) fmt = AL_FORMAT_MONO8;
            else if (vb->pc_channels[v] == 2 && vb->pc_bits[v] == 8) fmt = AL_FORMAT_STEREO8;
            if (vb->al_buffers[v]) {
                alDeleteBuffers(1, &vb->al_buffers[v]);
                vb->al_buffers[v] = 0;
            }
            alGenBuffers(1, &vb->al_buffers[v]);
            alBufferData(vb->al_buffers[v], fmt, cur + off, (ALsizei)sz, (ALsizei)vb->pc_rates[v]);
            vb->vag_loops[v] = 0;
        }
        return vabid;
    }

    /* VAG index 0 is unused padding in PS1 VAB format; samples are 1..num_vags */
    cur += vb->vag_sizes[0];
    for (int v = 1; v <= vb->num_vags && v < MAX_VAGS; v++) {
        uint32_t sz = vb->vag_sizes[v];
        if (sz >= 16) {
            uint32_t num_samples = 0;
            int loop_flag = 0;
            int16_t* pcm = decode_spu_adpcm(cur, sz, &num_samples, &loop_flag);
            if (pcm && num_samples > 0) {
                if (vb->al_buffers[v]) {
                    alDeleteBuffers(1, &vb->al_buffers[v]);
                    vb->al_buffers[v] = 0;
                }
                alGenBuffers(1, &vb->al_buffers[v]);
                alBufferData(vb->al_buffers[v], AL_FORMAT_MONO16, pcm,
                             (ALsizei)(num_samples * sizeof(int16_t)), 44100);
                vb->vag_loops[v] = loop_flag;
            }
            free(pcm);
        }
        cur += sz;
    }
    return vabid;
}

short SsVabTransCompleted(short immediateFlag) {
    (void)immediateFlag;
    return 1;
}

void SsVabClose(short vabid) {
    if (vabid < 0 || vabid >= MAX_VABS || !s_vabs[vabid].in_use) return;
    VabBank* vb = &s_vabs[vabid];
    for (int i = 0; i < MAX_VOICES; i++) {
        if (s_voices[i].source && s_voices[i].vabid == vabid) {
            alSourceStop(s_voices[i].source);
            alSourcei(s_voices[i].source, AL_BUFFER, 0);
            s_voices[i].active = 0;
            s_voices[i].vabid  = -1;
        }
    }
    for (int v = 0; v < MAX_VAGS; v++) {
        if (vb->al_buffers[v]) {
            alDeleteBuffers(1, &vb->al_buffers[v]);
            vb->al_buffers[v] = 0;
        }
    }
    vb->in_use = 0;
}

static const VagAtr* find_tone(const VabBank* vb, int prog, int tone, int note) {
    if (prog < 0 || prog >= MAX_PROGS) return NULL;
    if (tone >= 0 && tone < TONES_PER_PRG && vb->has_tone[prog][tone] && vb->tones[prog][tone].vag > 0) {
        return &vb->tones[prog][tone];
    }
    for (int t = 0; t < TONES_PER_PRG; t++) {
        if (vb->has_tone[prog][t] && vb->tones[prog][t].vag > 0) {
            if (note >= vb->tones[prog][t].min && note <= vb->tones[prog][t].max) {
                return &vb->tones[prog][t];
            }
        }
    }
    for (int t = 0; t < TONES_PER_PRG; t++) {
        if (vb->has_tone[prog][t] && vb->tones[prog][t].vag > 0) {
            return &vb->tones[prog][t];
        }
    }
    return NULL;
}

short SsUtKeyOnV(short voice, short vabid, short prog, short tone, short note, short fine, short voll, short volr) {
    ensure_al_context();
    if (voice < 0 || voice >= MAX_VOICES) return -1;
    if (vabid < 0 || vabid >= MAX_VABS || !s_vabs[vabid].in_use) return -1;
    if (!s_voices[voice].source) return -1;

    VabBank* vb = &s_vabs[vabid];
    const VagAtr* ta = find_tone(vb, prog, tone, note);
    if (!ta || ta->vag <= 0 || ta->vag >= MAX_VAGS) return -1;
    ALuint buf = vb->al_buffers[ta->vag];
    if (!buf) return -1;

    alSourceStop(s_voices[voice].source);
    alSourcei(s_voices[voice].source, AL_BUFFER, (ALint)buf);
    alSourcei(s_voices[voice].source, AL_LOOPING, vb->vag_loops[ta->vag] ? AL_TRUE : AL_FALSE);
    alSourcef(s_voices[voice].source, AL_PITCH, calc_pitch_ratio(note, fine, ta->center, ta->shift));
    apply_voice_vol(voice, voll, volr);
    alSourcePlay(s_voices[voice].source);

    s_voices[voice].vabid  = vabid;
    s_voices[voice].prog   = prog;
    s_voices[voice].tone   = tone;
    s_voices[voice].note   = note;
    s_voices[voice].fine   = fine;
    s_voices[voice].active = 1;
    return voice;
}

short SsUtKeyOffV(short voice) {
    if (voice < 0 || voice >= MAX_VOICES) return -1;
    if (s_voices[voice].source) {
        alSourceStop(s_voices[voice].source);
        alSourcei(s_voices[voice].source, AL_BUFFER, 0);
    }
    s_voices[voice].active = 0;
    s_voices[voice].vabid  = -1;
    return 0;
}

void FroggerSnd_SetVoiceLoop(short voice, int loop) {
    if (voice < 0 || voice >= MAX_VOICES) return;
    if (s_voices[voice].source) {
        alSourcei(s_voices[voice].source, AL_LOOPING, loop ? AL_TRUE : AL_FALSE);
    }
}

short SsUtSetVVol(short vc, short voll, short volr) {
    apply_voice_vol(vc, voll, volr);
    return 0;
}

short SsUtChangePitch(short vc, short vabid, short prog, short old_note, short old_fine, short new_note, short new_fine) {
    (void)old_note; (void)old_fine;
    if (vc < 0 || vc >= MAX_VOICES || !s_voices[vc].source) return -1;
    if (vabid < 0 || vabid >= MAX_VABS || !s_vabs[vabid].in_use) return -1;
    const VagAtr* ta = find_tone(&s_vabs[vabid], prog, s_voices[vc].tone, new_note);
    if (!ta) return -1;
    alSourcef(s_voices[vc].source, AL_PITCH, calc_pitch_ratio(new_note, new_fine, ta->center, ta->shift));
    s_voices[vc].note = new_note;
    s_voices[vc].fine = new_fine;
    return 0;
}

short SsUtPitchBend(short vc, short vabid, short prog, short note, short pbend) {
    if (vc < 0 || vc >= MAX_VOICES || !s_voices[vc].source) return -1;
    if (vabid < 0 || vabid >= MAX_VABS || !s_vabs[vabid].in_use) return -1;
    const VagAtr* ta = find_tone(&s_vabs[vabid], prog, s_voices[vc].tone, note);
    if (!ta) return -1;
    /* pbend 0..127 with 64 = center */
    double bend_semi = ((double)(pbend - 64) / 64.0) * 2.0;
    float base = calc_pitch_ratio(note, s_voices[vc].fine, ta->center, ta->shift);
    alSourcef(s_voices[vc].source, AL_PITCH, (float)(base * pow(2.0, bend_semi / 12.0)));
    return 0;
}

short SsUtChangeADSR(short vc, short vabid, short prog, short old_note, u_short adsr1, u_short adsr2) {
    (void)vc; (void)vabid; (void)prog; (void)old_note; (void)adsr1; (void)adsr2;
    return 0;
}

void FroggerSnd_GetKeyStatus(char* status24) {
    if (!status24) return;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (s_voices[i].source && s_voices[i].active) {
            ALint state = AL_STOPPED;
            alGetSourcei(s_voices[i].source, AL_SOURCE_STATE, &state);
            if (state == AL_PLAYING || state == AL_PAUSED) {
                status24[i] = 1; /* SPU_ON */
                continue;
            }
            alSourcei(s_voices[i].source, AL_BUFFER, 0);
            s_voices[i].active = 0;
            s_voices[i].vabid  = -1;
        }
        status24[i] = 0; /* SPU_OFF */
    }
}

void FroggerSnd_UpdateVoices(void) {}

int FroggerSnd_GetActiveVoiceCount(void) {
    int count = 0;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (s_voices[i].source && s_voices[i].active) {
            ALint state = AL_STOPPED;
            alGetSourcei(s_voices[i].source, AL_SOURCE_STATE, &state);
            if (state == AL_PLAYING || state == AL_PAUSED) count++;
        }
    }
    return count;
}

void FroggerSnd_Shutdown(void) {
    for (int i = 0; i < MAX_VABS; i++) {
        if (s_vabs[i].in_use) SsVabClose((short)i);
    }
    for (int i = 0; i < MAX_VOICES; i++) {
        if (s_voices[i].source) {
            alDeleteSources(1, &s_voices[i].source);
            s_voices[i].source = 0;
        }
    }
    if (s_owns_al) {
        alcMakeContextCurrent(NULL);
        if (s_al_context) alcDestroyContext(s_al_context);
        if (s_al_device)  alcCloseDevice(s_al_device);
        s_al_context = NULL;
        s_al_device  = NULL;
        s_owns_al = 0;
    }
    s_inited = 0;
}

/* ============================================================================
 * Phase 3: Build 01 Ancient Ruins VAB Soundbank (mods/arn/ruins.vh + ruins.vb)
 * Loaded directly into VAB slot 6 (THEME_ARN) with strict buffer bounds checks.
 * ============================================================================ */
static short s_ruins_vab_id = -1;

static uint8_t* read_ruins_file(const char* rel_path, size_t* out_size) {
    extern const char* FroggerWin32_GetModsDir(void);
    const char* mods_dir = FroggerWin32_GetModsDir();
    char path_buf[512];
    FILE* f = NULL;
    if (mods_dir && mods_dir[0]) {
        snprintf(path_buf, sizeof(path_buf), "%s/%s", mods_dir, rel_path);
        f = fopen(path_buf, "rb");
    }
    if (!f) {
        snprintf(path_buf, sizeof(path_buf), "mods/%s", rel_path);
        f = fopen(path_buf, "rb");
    }
    if (!f) {
        snprintf(path_buf, sizeof(path_buf), "../mods/%s", rel_path);
        f = fopen(path_buf, "rb");
    }
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    uint8_t* buf = (uint8_t*)malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_size = (size_t)sz;
    return buf;
}

void FroggerWin32_CloseRuinsVab(void) {
    if (s_ruins_vab_id >= 0) {
        SsVabClose(s_ruins_vab_id);
        s_ruins_vab_id = -1;
    }
}

int FroggerWin32_LoadRuinsVab(void) {
    if (s_ruins_vab_id >= 0 && s_vabs[s_ruins_vab_id].in_use) {
        return 1;
    }
    size_t vh_sz = 0, vb_sz = 0;
    uint8_t* vh = read_ruins_file("arn/ruins.vh", &vh_sz);
    uint8_t* vb = read_ruins_file("arn/ruins.vb", &vb_sz);
    if (!vh || !vb) {
        free(vh);
        free(vb);
        return 0;
    }
    /* Strict bounds validation before handing to SsVabOpenHead / SsVabTransBody */
    if (vh_sz < 32 + 128 * 16 + 512 || memcmp(vh, "pBAV", 4) != 0) {
        free(vh);
        free(vb);
        return 0;
    }
    uint16_t num_progs = (uint16_t)(vh[18] | (vh[19] << 8));
    uint16_t num_vags  = (uint16_t)(vh[22] | (vh[23] << 8));
    size_t min_vh_sz = 32u + 128u * 16u + (size_t)num_progs * 512u + 512u;
    if (num_progs > 128 || num_vags >= MAX_VAGS || vh_sz < min_vh_sz) {
        free(vh);
        free(vb);
        return 0;
    }
    const uint8_t* vag_tbl = vh + 32u + 128u * 16u + (size_t)num_progs * 512u;
    size_t total_vb = 0;
    for (int v = 0; v <= num_vags && v < 256; v++) {
        uint16_t w = (uint16_t)(vag_tbl[v * 2] | (vag_tbl[v * 2 + 1] << 8));
        total_vb += (size_t)w * 8u;
    }
    if (total_vb > vb_sz) {
        free(vh);
        free(vb);
        return 0;
    }
    short id = SsVabOpenHead(vh, 6 /* THEME_ARN */);
    if (id >= 0) {
        SsVabTransBody(vb, id);
        s_ruins_vab_id = id;
        printf("[FroggerSnd] Loaded Build 01 Ruins VAB into slot %d (%u progs, %u VAGs).\n",
               (int)id, (unsigned)num_progs, (unsigned)num_vags);
    }
    free(vh);
    free(vb);
    return (s_ruins_vab_id >= 0) ? 1 : 0;
}

void FroggerWin32_PlayRuinsCue(int prog, int tone, int note) {
    if (s_ruins_vab_id < 0 || !s_vabs[s_ruins_vab_id].in_use) {
        if (!FroggerWin32_LoadRuinsVab()) return;
    }
    /* Pick a free voice (prefer upper voices 18..23 to avoid colliding with gameplay SFX) */
    char status[24];
    FroggerSnd_GetKeyStatus(status);
    short voice = 22;
    for (int i = 23; i >= 12; i--) {
        if (status[i] == 0) {
            voice = (short)i;
            break;
        }
    }
    VabBank* vb = &s_vabs[s_ruins_vab_id];
    int use_prog = prog;
    if (use_prog < 0 || use_prog >= MAX_PROGS || !find_tone(vb, use_prog, tone, note)) {
        for (int p = 0; p < MAX_PROGS; p++) {
            if (find_tone(vb, p, 0, note)) {
                use_prog = p;
                tone = 0;
                break;
            }
        }
    }
    SsUtKeyOnV(voice, s_ruins_vab_id, (short)use_prog, (short)tone, (short)note, 0, 96, 96);
}
