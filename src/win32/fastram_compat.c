/* Replacement for PS1 D-Cache scratchpad globals (FASTRAM.S + API.SRC/MR_FAST.S) */
#include "mr_all.h"

ULONG           saved_stack = 0;
ULONG           stack_safety = 0xBEEFBABE;

MR_ULONG        MRFrame_index = 0;

MR_VIEWPORT*    MRDefault_vp = NULL;
MR_OT_ENTRY*    MRDefault_vp_ot = NULL;

MR_LONG         MRFast_long = 0;

MR_MAT          MRViewtrans;
MR_MAT*         MRViewtrans_ptr = &MRViewtrans;
MR_MAT*         MRWorldtrans_ptr = NULL;

MR_MAT          MRLight_matrix;
MR_MAT*         MRLight_matrix_ptr = &MRLight_matrix;

MR_MAT          MRTemp_matrix;
MR_SVEC         MRTemp_svec;

MR_VIEWPORT*    MRVp_ptr = NULL;
MR_USHORT       MRVp_otz_shift = 0;
MR_USHORT       MRVp_ot_size = 0;
MR_USHORT       MRVp_disp_w = 320;
MR_USHORT       MRVp_disp_h = 240;
MR_ULONG        MRVp_fog_near_distance = 0;
MR_ULONG        MRVp_fog_far_distance = 0;
MR_OT_ENTRY*    MRVp_work_ot = NULL;

/* Stub for PS1 crash handler (MR_M_CRA.S) */
void MRExceptionInstall(MR_ULONG mode) { (void)mode; }
void MRExceptionHandler(void) {}
