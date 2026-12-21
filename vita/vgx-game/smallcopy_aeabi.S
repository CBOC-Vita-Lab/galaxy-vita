// Pure Thumb-2 integer __aeabi_mem* wrappers for ARM RTABI section 5.3.4 compliance.
//
// CRITICAL: ARM RTABI requires __aeabi_memcpy*, __aeabi_memmove*, __aeabi_memset*, and
// __aeabi_memclr* to preserve ALL VFP/NEON registers (q0-q15). Wrapping them in pure
// integer Thumb-2 assembly ensures compiler-generated calls never touch q0-q15 and never
// enter NEON wrappers or libc paths that might use VFP/NEON.
//
// CRITICAL ARM EABI argument order:
//   * __aeabi_memmove{,4,8}(void* dst, const void* src, size_t n) -> r0=dst, r1=src, r2=n
//   * __aeabi_memset{,4,8}(void* dst, size_t n, int c)            -> r0=dst, r1=n, r2=c
//   * __aeabi_memclr{,4,8}(void* dst, size_t n)                   -> r0=dst, r1=n
//
// Uncached CDRAM guard: if dst or src lies in [0x60000000, 0x80000000), use pure integer
// aligned-word / byte loops (never tail-call __real_sceClibMemcpy, which could touch VFP/NEON
// registers in violation of ARM RTABI section 5.3.4).
// NEVER use ldm/stm/ldrd/strd on unaligned pointers (ARMv7 DFSR 0x801 alignment fault).

    .syntax unified
    .thumb
    .arch armv7-a

    .section .text.__wrap___aeabi_memcpy, "ax", %progbits
    .balign 4
    .global __wrap___aeabi_memcpy
    .type __wrap___aeabi_memcpy, %function
    .thumb_func
__wrap___aeabi_memcpy:
    .global __wrap___aeabi_memcpy4
    .type __wrap___aeabi_memcpy4, %function
    .thumb_func
__wrap___aeabi_memcpy4:
    .global __wrap___aeabi_memcpy8
    .type __wrap___aeabi_memcpy8, %function
    .thumb_func
__wrap___aeabi_memcpy8:
    cmp     r2, #0
    beq     .Ldone
    cmp     r2, #15
    bls     .Ltiny_scalar

    // Gate fast ldmia/stmia & unaligned paths on g_smallcopy_aeabi_enabled (0 during early CRT
    // init and Safe Mode GXV_SMALLCOPY=0 -> strictly 4-byte-aligned single-word / byte integer copy).
    movw    r12, #:lower16:g_smallcopy_aeabi_enabled
    movt    r12, #:upper16:g_smallcopy_aeabi_enabled
    ldr     r3, [r12]
    cmp     r3, #0
    beq     .Lcdram_copy

    // 1-MiB uncached bitmap check on dst (r0) and src (r1) covering CDRAM, USER_RW_UNCACHE,
    // USER_MAIN_PHYCONT_NC_RW, and DEVICE_RW (shared with smallcopy_wrap.cpp).
    // Preserves ALL VFP/NEON registers (q0-q15).
    push    {r4}
    movw    r12, #:lower16:g_smallcopy_uncached_mb
    movt    r12, #:upper16:g_smallcopy_uncached_mb
    sub     r4, r2, #1
    add     r3, r0, r4
    eor     r3, r3, r0
    cmp     r3, #0x00100000
    bhs     .Lcdram_copy_pop4
    add     r3, r1, r4
    eor     r3, r3, r1
    cmp     r3, #0x00100000
    bhs     .Lcdram_copy_pop4
    lsrs    r3, r0, #25
    ldr     r3, [r12, r3, lsl #2]
    ubfx    r4, r0, #20, #5
    lsrs    r3, r3, r4
    tst     r3, #1
    bne     .Lcdram_copy_pop4
    lsrs    r3, r1, #25
    ldr     r3, [r12, r3, lsl #2]
    ubfx    r4, r1, #20, #5
    lsrs    r3, r3, r4
    tst     r3, #1
    bne     .Lcdram_copy_pop4
    pop     {r4}

    cmp     r2, #32
    blo     .Lsmall_check

    orr     r3, r0, r1
    ands    r3, r3, #3
    bne     .Lunaligned_16

    // Both dst and src are 4-byte aligned and n >= 32: 32-byte integer ldmia/stmia loop.
    push    {r4-r10, lr}
.Lloop32:
    // RC-11: single prefetch 3 cache lines ahead per 32-byte step (avoids redundant duplicate pld).
    pld     [r1, #96]
    ldmia   r1!, {r3-r10}
    stmia   r0!, {r3-r10}
    subs    r2, r2, #32
    cmp     r2, #32
    bhs     .Lloop32
    pop     {r4-r10, lr}
    b       .Lsmall_check

.Lunaligned_16:
    // Unaligned n >= 32: ARMv7 hardware supports unaligned ldr/str (never ldm/stm).
.Lloop16_unaligned:
    ldr     r3, [r1, #0]
    ldr     r12, [r1, #4]
    str     r3, [r0, #0]
    str     r12, [r0, #4]
    ldr     r3, [r1, #8]
    ldr     r12, [r1, #12]
    str     r3, [r0, #8]
    str     r12, [r0, #12]
    adds    r1, r1, #16
    adds    r0, r0, #16
    subs    r2, r2, #16
    cmp     r2, #16
    bhs     .Lloop16_unaligned

.Lsmall_check:
    cmp     r2, #4
    blo     .Lbytes
.Lword_loop:
    ldr     r3, [r1], #4
    str     r3, [r0], #4
    subs    r2, r2, #4
    cmp     r2, #4
    bhs     .Lword_loop

.Lbytes:
    cmp     r2, #0
    beq     .Ldone
.Lbyte_loop:
    ldrb    r3, [r1], #1
    strb    r3, [r0], #1
    subs    r2, r2, #1
    bne     .Lbyte_loop

.Ldone:
    bx      lr

.Lcdram_copy_pop4:
    pop     {r4}
.Ltiny_scalar:
    // Strictly scalar 4-byte-aligned / byte fast path (safe on both cached and uncached memory).
    orr     r3, r0, r1
    tst     r3, #3
    beq     .Lsmall_check
.Lcdram_copy:
    // Pure Thumb-2 integer copy for uncached CDRAM (ZERO VFP/NEON regs touched).
    // Only use 32-bit ldr/str when dst and src share alignment mod 4; otherwise copy bytes.
    eor     r3, r0, r1
    tst     r3, #3
    bne     .Lbyte_loop
.Lcdram_head:
    tst     r0, #3
    beq     .Lsmall_check
    ldrb    r3, [r1], #1
    strb    r3, [r0], #1
    subs    r2, r2, #1
    beq     .Ldone
    b       .Lcdram_head

    .size __wrap___aeabi_memcpy, . - __wrap___aeabi_memcpy

    .section .text.__wrap___aeabi_memmove, "ax", %progbits
    .balign 4
    .global __wrap___aeabi_memmove
    .type __wrap___aeabi_memmove, %function
    .thumb_func
__wrap___aeabi_memmove:
    .global __wrap___aeabi_memmove4
    .type __wrap___aeabi_memmove4, %function
    .thumb_func
__wrap___aeabi_memmove4:
    .global __wrap___aeabi_memmove8
    .type __wrap___aeabi_memmove8, %function
    .thumb_func
__wrap___aeabi_memmove8:
    cmp     r2, #0
    beq     .Lmm_done
    cmp     r0, r1
    beq     .Lmm_done
    bls     .Lmm_forward
    sub     r3, r0, r1
    cmp     r3, r2
    blo     .Lmm_backward
.Lmm_forward:
    b.w     __wrap___aeabi_memcpy

.Lmm_backward:
    // Backward copy (dst > src && dst - src < n).
    cmp     r2, #15
    bls     .Lmm_back_cdram
    movw    r12, #:lower16:g_smallcopy_aeabi_enabled
    movt    r12, #:upper16:g_smallcopy_aeabi_enabled
    ldr     r3, [r12]
    cmp     r3, #0
    beq     .Lmm_back_cdram

    // 1-MiB uncached bitmap check on dst (r0) and src (r1) before advancing to end.
    push    {r4}
    movw    r12, #:lower16:g_smallcopy_uncached_mb
    movt    r12, #:upper16:g_smallcopy_uncached_mb
    sub     r4, r2, #1
    add     r3, r0, r4
    eor     r3, r3, r0
    cmp     r3, #0x00100000
    bhs     .Lmm_back_cdram_pop4
    add     r3, r1, r4
    eor     r3, r3, r1
    cmp     r3, #0x00100000
    bhs     .Lmm_back_cdram_pop4
    lsrs    r3, r0, #25
    ldr     r3, [r12, r3, lsl #2]
    ubfx    r4, r0, #20, #5
    lsrs    r3, r3, r4
    tst     r3, #1
    bne     .Lmm_back_cdram_pop4
    lsrs    r3, r1, #25
    ldr     r3, [r12, r3, lsl #2]
    ubfx    r4, r1, #20, #5
    lsrs    r3, r3, r4
    tst     r3, #1
    bne     .Lmm_back_cdram_pop4
    pop     {r4}

    adds    r0, r0, r2
    adds    r1, r1, r2

    cmp     r2, #32
    blo     .Lmm_back_small

    orr     r3, r0, r1
    ands    r3, r3, #3
    bne     .Lmm_back_unaligned

    push    {r4-r10, lr}
.Lmm_back_loop32:
    ldmdb   r1!, {r3-r10}
    stmdb   r0!, {r3-r10}
    subs    r2, r2, #32
    cmp     r2, #32
    bhs     .Lmm_back_loop32
    pop     {r4-r10, lr}
    b       .Lmm_back_small

.Lmm_back_unaligned:
.Lmm_back_loop16_unaligned:
    subs    r1, r1, #16
    subs    r0, r0, #16
    ldr     r3, [r1, #12]
    ldr     r12, [r1, #8]
    str     r3, [r0, #12]
    str     r12, [r0, #8]
    ldr     r3, [r1, #4]
    ldr     r12, [r1, #0]
    str     r3, [r0, #4]
    str     r12, [r0, #0]
    subs    r2, r2, #16
    cmp     r2, #16
    bhs     .Lmm_back_loop16_unaligned

.Lmm_back_small:
    cmp     r2, #4
    blo     .Lmm_back_bytes
.Lmm_back_word_loop:
    ldr     r3, [r1, #-4]!
    str     r3, [r0, #-4]!
    subs    r2, r2, #4
    cmp     r2, #4
    bhs     .Lmm_back_word_loop

.Lmm_back_bytes:
    cmp     r2, #0
    beq     .Lmm_done
.Lmm_back_byte_loop:
    ldrb    r3, [r1, #-1]!
    strb    r3, [r0, #-1]!
    subs    r2, r2, #1
    bne     .Lmm_back_byte_loop

.Lmm_done:
    bx      lr

.Lmm_back_cdram_pop4:
    pop     {r4}
.Lmm_back_cdram:
    adds    r0, r0, r2
    adds    r1, r1, r2
    eor     r3, r0, r1
    tst     r3, #3
    bne     .Lmm_back_byte_loop
.Lmm_back_cdram_tail:
    tst     r0, #3
    beq     .Lmm_back_small
    ldrb    r3, [r1, #-1]!
    strb    r3, [r0, #-1]!
    subs    r2, r2, #1
    beq     .Lmm_done
    b       .Lmm_back_cdram_tail

    .size __wrap___aeabi_memmove, . - __wrap___aeabi_memmove

    .section .text.__wrap___aeabi_memset, "ax", %progbits
    .balign 4
    .global __wrap___aeabi_memclr
    .type __wrap___aeabi_memclr, %function
    .thumb_func
__wrap___aeabi_memclr:
    .global __wrap___aeabi_memclr4
    .type __wrap___aeabi_memclr4, %function
    .thumb_func
__wrap___aeabi_memclr4:
    .global __wrap___aeabi_memclr8
    .type __wrap___aeabi_memclr8, %function
    .thumb_func
__wrap___aeabi_memclr8:
    movs    r2, #0
    .global __wrap___aeabi_memset
    .type __wrap___aeabi_memset, %function
    .thumb_func
__wrap___aeabi_memset:
    .global __wrap___aeabi_memset4
    .type __wrap___aeabi_memset4, %function
    .thumb_func
__wrap___aeabi_memset4:
    .global __wrap___aeabi_memset8
    .type __wrap___aeabi_memset8, %function
    .thumb_func
__wrap___aeabi_memset8:
    // ARM RTABI arg order: r0 = dst, r1 = n, r2 = c (byte value).
    cmp     r1, #0
    beq     .Lms_done

    uxtb    r2, r2
    cmp     r1, #4
    blo     .Lms_bytes

    // Broadcast byte in r2 across all 4 bytes of r2 (0x01010101 * c).
    orr     r2, r2, r2, lsl #8
    orr     r2, r2, r2, lsl #16

    // Align dst (r0) to 4 bytes so all subsequent stmia/str are 4-byte aligned
    // (safe on both cached RAM and uncached CDRAM, zero DFSR 0x801 faults).
.Lms_align4:
    tst     r0, #3
    beq     .Lms_aligned4
    strb    r2, [r0], #1
    subs    r1, r1, #1
    b       .Lms_align4

.Lms_aligned4:
    cmp     r1, #16
    blo     .Lms_words

    // Gate stmia bursts on g_smallcopy_aeabi_enabled (0 in early CRT init / Safe Mode -> aligned single-word str).
    movw    r12, #:lower16:g_smallcopy_aeabi_enabled
    movt    r12, #:upper16:g_smallcopy_aeabi_enabled
    ldr     r3, [r12]
    cmp     r3, #0
    beq     .Lms_words

    // Avoid stmia bursts on uncached/device memblocks (CDRAM, USER_RW_UNCACHE, DEVICE_RW)
    // or spans crossing a 1-MiB boundary; fall back to aligned single-word str stores.
    sub     r3, r1, #1
    add     r3, r0, r3
    eor     r3, r0, r3
    cmp     r3, #0x00100000
    bhs     .Lms_words
    movw    r12, #:lower16:g_smallcopy_uncached_mb
    movt    r12, #:upper16:g_smallcopy_uncached_mb
    lsrs    r3, r0, #25
    ldr     r12, [r12, r3, lsl #2]
    ubfx    r3, r0, #20, #5
    lsrs    r12, r12, r3
    tst     r12, #1
    bne     .Lms_words

    cmp     r1, #32
    blo     .Lms_check16
    push    {r4-r9}
    mov     r3, r2
    mov     r4, r2
    mov     r5, r2
    mov     r6, r2
    mov     r7, r2
    mov     r8, r2
    mov     r9, r2
.Lms_loop32:
    stmia   r0!, {r2-r9}
    subs    r1, r1, #32
    cmp     r1, #32
    bhs     .Lms_loop32
    pop     {r4-r9}

.Lms_check16:
    cmp     r1, #16
    blo     .Lms_words
    push    {r4}
    mov     r3, r2
    mov     r4, r2
    mov     r12, r2
.Lms_loop16:
    stmia   r0!, {r2, r3, r4, r12}
    subs    r1, r1, #16
    cmp     r1, #16
    bhs     .Lms_loop16
    pop     {r4}

.Lms_words:
    cmp     r1, #4
    blo     .Lms_bytes
.Lms_word_loop:
    str     r2, [r0], #4
    subs    r1, r1, #4
    cmp     r1, #4
    bhs     .Lms_word_loop

.Lms_bytes:
    cmp     r1, #0
    beq     .Lms_done
.Lms_byte_loop:
    strb    r2, [r0], #1
    subs    r1, r1, #1
    bne     .Lms_byte_loop

.Lms_done:
    bx      lr

    .size __wrap___aeabi_memclr, . - __wrap___aeabi_memclr
