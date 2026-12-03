/*
 * WAV Music Player mapping PS1 XA (file_id 0..4, channel 0..6) to extracted FroggerPS1OST WAVs.
 * Uses OpenAL-soft with direct PCM buffer upload (clean looping, instant seek, zero stutter).
 */
#include "audio_xa_wav.h"
#include <AL/al.h>
#include <AL/alc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static char   s_ost_root[512] = "resources/discs/FroggerPS1OST";
static ALuint s_bgm_source = 0;
static ALuint s_bgm_buffer = 0;
static float  s_bgm_vol    = 0.7f;
static int    s_bgm_mute_override = 0;
static int    s_cur_file   = -1;
static int    s_cur_chan   = -1;

static uint16_t u16le(const uint8_t* p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t u32le(const uint8_t* p) { return (uint32_t)(p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)); }

void FroggerXA_SetRootDir(const char* ost_dir) {
    if (ost_dir && ost_dir[0]) {
        strncpy(s_ost_root, ost_dir, sizeof(s_ost_root) - 1);
        s_ost_root[sizeof(s_ost_root) - 1] = '\0';
    }
}

void FroggerXA_Init(void) {
    if (!s_bgm_source && alcGetCurrentContext() != NULL) {
        alGenSources(1, &s_bgm_source);
        alSourcei(s_bgm_source, AL_SOURCE_RELATIVE, AL_TRUE);
        alSource3f(s_bgm_source, AL_POSITION, 0.0f, 0.0f, 0.0f);
        alSourcef(s_bgm_source, AL_GAIN, s_bgm_mute_override ? 0.0f : s_bgm_vol);
    }
}

/* Locate LTUNES{file+1}/L_TUNES{file+1}[{chan}]*.wav on Windows */
static int find_track_wav(int file_id, int channel, char* out_path, size_t out_sz) {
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
        alGenBuffers(1, &albuf);
        alBufferData(albuf, fmt, pcm_ptr, (ALsizei)pcm_size, (ALsizei)sample_rate);
    }
    free(buf);
    return albuf;
}

void FroggerXA_Play(int file_id, int channel, int loop) {
    FroggerXA_Init();
    if (!s_bgm_source) return;
    if (file_id == s_cur_file && channel == s_cur_chan && FroggerXA_IsPlaying()) return;

    FroggerXA_Stop();

    char path[640];
    if (!find_track_wav(file_id, channel, path, sizeof(path))) {
        fprintf(stderr, "[FroggerXA] Track WAV not found for file=%d ch=%d\n", file_id, channel);
        return;
    }

    s_bgm_buffer = load_wav_to_al(path);
    if (!s_bgm_buffer) return;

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
