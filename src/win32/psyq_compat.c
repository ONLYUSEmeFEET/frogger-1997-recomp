/*
 * Missing Psy-Q SDK Functions & GTE Helpers for Frogger (1997) on PsyCross
 */
#include <types.h>
#include <libgte.h>
#include <libgpu.h>
#include <libcd.h>
#include <libpad.h>
#include <inline_c.h>
#include <gtereg.h>
#include "audio_xa_wav.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

/* --- 1. Psy-Q Fixed-Point Vector / Matrix Math (libgte) --- */

void OuterProduct12(VECTOR* v0, VECTOR* v1, VECTOR* v2) {
    int64_t x = ((int64_t)v0->vy * (int64_t)v1->vz - (int64_t)v0->vz * (int64_t)v1->vy) >> 12;
    int64_t y = ((int64_t)v0->vz * (int64_t)v1->vx - (int64_t)v0->vx * (int64_t)v1->vz) >> 12;
    int64_t z = ((int64_t)v0->vx * (int64_t)v1->vy - (int64_t)v0->vy * (int64_t)v1->vx) >> 12;
    v2->vx = (int32_t)x;
    v2->vy = (int32_t)y;
    v2->vz = (int32_t)z;
}

long VectorNormal(VECTOR* v0, VECTOR* v1) {
    double x = (double)v0->vx;
    double y = (double)v0->vy;
    double z = (double)v0->vz;
    double sq = x * x + y * y + z * z;
    if (sq < 1.0) {
        v1->vx = 4096;
        v1->vy = 0;
        v1->vz = 0;
        return 0;
    }
    double len = sqrt(sq);
    double inv = 4096.0 / len;
    v1->vx = (int32_t)(x * inv);
    v1->vy = (int32_t)(y * inv);
    v1->vz = (int32_t)(z * inv);
    return (long)sq;
}

long VectorNormalS(VECTOR* v0, SVECTOR* v1) {
    VECTOR tmp;
    long r = VectorNormal(v0, &tmp);
    v1->vx = (short)tmp.vx;
    v1->vy = (short)tmp.vy;
    v1->vz = (short)tmp.vz;
    return r;
}

long VectorNormalSS(SVECTOR* v0, SVECTOR* v1) {
    VECTOR in;
    in.vx = v0->vx;
    in.vy = v0->vy;
    in.vz = v0->vz;
    return VectorNormalS(&in, v1);
}

MATRIX* TransposeMatrix(MATRIX* m0, MATRIX* m1) {
    MATRIX tmp;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            tmp.m[r][c] = m0->m[c][r];
        }
    }
    memcpy(m1->m, tmp.m, sizeof(tmp.m));
    return m1;
}

VECTOR* ApplyTransposeMatrixLV(MATRIX* m, VECTOR* v0, VECTOR* v1) {
    int64_t x = ((int64_t)m->m[0][0] * v0->vx + (int64_t)m->m[1][0] * v0->vy + (int64_t)m->m[2][0] * v0->vz) >> 12;
    int64_t y = ((int64_t)m->m[0][1] * v0->vx + (int64_t)m->m[1][1] * v0->vy + (int64_t)m->m[2][1] * v0->vz) >> 12;
    int64_t z = ((int64_t)m->m[0][2] * v0->vx + (int64_t)m->m[1][2] * v0->vy + (int64_t)m->m[2][2] * v0->vz) >> 12;
    v1->vx = (int32_t)x;
    v1->vy = (int32_t)y;
    v1->vz = (int32_t)z;
    return v1;
}

/* --- 2. Psy-Q GTE Store Helpers (preserving PsyCross PGXP-Z hooks) --- */

void gte_stlvnl2(long* r0) {
    VECTOR v;
    gte_stlvnl(&v);
    if (r0) *r0 = v.vz;
}

void gte_stsxy3_f3(POLY_F3* p) {
    gte_stsxy3((long*)&p->x0, (long*)&p->x1, (long*)&p->x2);
}

void gte_stsxy3_ft3(POLY_FT3* p) {
    gte_stsxy3((long*)&p->x0, (long*)&p->x1, (long*)&p->x2);
}

void gte_stsxy3_g3(POLY_G3* p) {
    gte_stsxy3((long*)&p->x0, (long*)&p->x1, (long*)&p->x2);
}

void gte_stsxy3_gt3(POLY_GT3* p) {
    gte_stsxy3((long*)&p->x0, (long*)&p->x1, (long*)&p->x2);
}

void gte_strgb3_g3(POLY_G3* p) {
    gte_strgb3((long*)&p->r0, (long*)&p->r1, (long*)&p->r2);
}

void gte_strgb3_g4(POLY_G4* p) {
    gte_strgb3((long*)&p->r0, (long*)&p->r1, (long*)&p->r2);
}

void gte_strgb3_gt3(POLY_GT3* p) {
    gte_strgb3((long*)&p->r0, (long*)&p->r1, (long*)&p->r2);
}

void gte_strgb3_gt4(POLY_GT4* p) {
    gte_strgb3((long*)&p->r0, (long*)&p->r1, (long*)&p->r2);
}

/* --- 3. GPU / CD / Kernel / Multitap Shims --- */

void SetDrawOffset(DR_OFFSET* p, u_short* ofs) {
    if (!p || !ofs) return;
    setlen(p, 1);
    /* PS1 GPU GP0(E5h) Drawing Offset: bits 0..10 = X (signed 11-bit), bits 11..21 = Y (signed 11-bit) */
    uint32_t x = (uint32_t)(ofs[0] & 0x7FFu);
    uint32_t y = (uint32_t)(ofs[1] & 0x7FFu);
    p->code[0] = 0xE5000000u | (y << 11) | x;
    p->code[1] = 0x00000000u;
}

int CdMix(CdlATV* vol) {
    if (vol) {
        int v = (vol->val0 + vol->val2) / 2;
        FroggerXA_SetVolume(v);
    }
    return 1;
}

long EnterCriticalSection(void) { return 1; }
void ExitCriticalSection(void) {}

void InitTAP(char* bufA, long lenA, char* bufB, long lenB) {
    InitPAD((u_char*)bufA, (int)lenA, (u_char*)bufB, (int)lenB);
}

void StartTAP(void) {
    StartPAD();
}

/* --- 4. MDEC Stream & PS1 BIOS Memcard Syscall Stubs --- */

int StCdIntrFlag = 0;
void StCdInterrupt(void) {}
u_int StFreeRing(u_int* base) { (void)base; return 0; }
u_int StGetNext(u_int** addr, u_int** header) { (void)addr; (void)header; return 1; }
void DecDCTout(u_long* buf, int size) { (void)buf; (void)size; }
int  DecDCTvlc2(u_long* bs, u_long* buf, void* table) { (void)bs; (void)buf; (void)table; return 0; }

void* firstfile(char* name, void* dir) { (void)name; (void)dir; return NULL; }
void* nextfile(void* dir) { (void)dir; return NULL; }
long  delete(char* name) { (void)name; return 0; }
long  format(char* dev) { (void)dev; return 0; }
