#ifndef FROGGER_FMV_STR_H
#define FROGGER_FMV_STR_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Plays a PlayStation 1 Mode2/2352 .STR movie (MDEC v2 video + interleaved
 * 4-bit Stereo 37800 Hz XA-ADPCM audio) directly from g_frogger_cfg.disc_image.
 *
 * Returns 1 if the user skipped the movie, 0 if it played to completion (or
 * could not be opened / was bypassed).
 */
int FroggerFMV_PlayStream(const char* filename, int expected_w, int expected_h, int max_frames);

/*
 * Optional automated verification helper: decodes up to target_frame of the
 * named .STR file, writes that RGB24 frame as a 24-bit BMP to out_bmp_path,
 * and prints audio/video verification stats. Returns 0 on success.
 */
int FroggerFMV_DumpFrameBMP(const char* filename, int target_frame, const char* out_bmp_path);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_FMV_STR_H */
