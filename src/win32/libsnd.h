#ifndef FROGGER_LIBSND_SHIM_H
#define FROGGER_LIBSND_SHIM_H

#include <types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SS_TICK60       1
#define SS_TICK50       2
#define SS_TICK120      3
#define SS_TICK240      4

#define SS_SERIAL_A     0
#define SS_SERIAL_B     1
#define SS_MIX          0
#define SS_REV          1
#define SS_SON          1
#define SS_SOFF         0

#define SS_WAIT_COMPLETED 1
#define SS_IMMEDIATE      0

typedef struct {
    unsigned short left;
    unsigned short right;
} SndVolume;

typedef struct {
    long    form;
    long    ver;
    long    id;
    u_long  fsize;
    u_short reserved0;
    u_short ps;
    u_short ts;
    u_short vs;
    u_char  mvol;
    u_char  pan;
    u_char  attr1;
    u_char  attr2;
    u_long  reserved1;
} VabHdr;

typedef struct {
    u_char  tones;
    u_char  mvol;
    u_char  prior;
    u_char  mode;
    u_char  mpan;
    char    reserved0;
    short   attr;
    u_long  reserved1;
    u_long  reserved2;
} ProgAtr;

typedef struct {
    u_char  prior;
    u_char  mode;
    u_char  vol;
    u_char  pan;
    u_char  center;
    u_char  shift;
    u_char  min;
    u_char  max;
    u_char  vibW;
    u_char  vibT;
    u_char  porW;
    u_char  porT;
    u_char  pbmin;
    u_char  pbmax;
    u_char  reserved1;
    u_char  reserved2;
    u_short adsr1;
    u_short adsr2;
    short   prog;
    short   vag;
    short   reserved[4];
} VagAtr;

void  SsInit(void);
void  SsStart(void);
void  SsSetTickMode(long tick_mode);
void  SsSetMVol(short voll, short volr);
void  SsSetSerialAttr(char s_num, char attr, char mode);
void  SsSetSerialVol(char s_num, short voll, short volr);

short SsVabOpenHead(u_char* addr, short vabid);
short SsVabTransBody(u_char* addr, short vabid);
short SsVabTransCompleted(short immediateFlag);
void  SsVabClose(short vabid);

short SsUtKeyOnV(short voice, short vabid, short prog, short tone, short note, short fine, short voll, short volr);
short SsUtKeyOffV(short voice);
short SsUtSetVVol(short vc, short voll, short volr);
short SsUtChangePitch(short vc, short vabid, short prog, short old_note, short old_fine, short new_note, short new_fine);
short SsUtPitchBend(short vc, short vabid, short prog, short note, short pbend);
short SsUtChangeADSR(short vc, short vabid, short prog, short old_note, u_short adsr1, u_short adsr2);

/* Hook called from Frogger frame loop / SpuGetAllKeysStatus bridge */
void  FroggerSnd_UpdateVoices(void);
void  FroggerSnd_Shutdown(void);
void  FroggerSnd_GetKeyStatus(char* status24);
int   FroggerSnd_GetActiveVoiceCount(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_LIBSND_SHIM_H */
