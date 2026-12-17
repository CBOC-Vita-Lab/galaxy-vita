/* FPSCR flush-to-zero and default-NaN (bits 24 and 25) for Vita helper/audio threads.
 *
 * On Cortex-A9 a denormal operand or result takes a slow VFP trap/microcode path;
 * with FZ=1 denormals flush to zero at full speed and DN=1 returns the default NaN.
 * NEVER call on Core 0 (the game thread keeps exact GameCube/Wii IEEE denormal rules).
 */
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

static inline void gxv_vita_fpu_thread_init(void) {
#if defined(__vita__) && defined(__ARM_FP)
    const char* e = getenv("GXV_VITA_FPU_FZ");
    if (e && strcmp(e, "0") == 0) return;
    uint32_t v;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(v));
    v |= (1u << 24) | (1u << 25);
    __asm__ volatile("vmsr fpscr, %0" : : "r"(v));
#endif
}

#ifdef __cplusplus
}
#endif
