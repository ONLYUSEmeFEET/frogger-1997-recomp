#ifndef FROGGER_AUDIO_XA_WAV_H
#define FROGGER_AUDIO_XA_WAV_H

#ifdef __cplusplus
extern "C" {
#endif

void FroggerXA_SetRootDir(const char* ost_dir);
void FroggerXA_SetDiscImage(const char* disc_path);
void FroggerXA_Init(void);
void FroggerXA_Play(int file_id, int channel, int loop);
void FroggerXA_Pause(void);
void FroggerXA_Resume(void);
void FroggerXA_Stop(void);
void FroggerXA_SetVolume(int vol_0_to_127);
void FroggerXA_SetMuteOverride(int mute);
int  FroggerXA_IsPlaying(void);
void FroggerXA_Shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_AUDIO_XA_WAV_H */
