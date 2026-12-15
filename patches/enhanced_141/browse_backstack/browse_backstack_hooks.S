#include "../common/fw_addrs.h"
    .syntax unified
    .arch armv4t
    .arm
    .text
    .align 2

    .global bb_pop_pre_trampoline
    .type bb_pop_pre_trampoline, %function
bb_pop_pre_trampoline:
    push    {r1, r2, r3, r12, lr}
    mov     r0, r4
    mov     r1, r7
    bl      bb_on_pop_pre
    ldr     r0, [r4, #0x104]
    pop     {r1, r2, r3, r12, pc}

    .global bb_pop_post_trampoline
    .type bb_pop_post_trampoline, %function
bb_pop_post_trampoline:
    push    {r0, r2, r3, r12, lr}
    mov     r0, r4
    bl      bb_on_pop_post
    mov     r1, r6
    pop     {r0, r2, r3, r12, pc}

    .global bb_query_clear_all_trampoline
    .type bb_query_clear_all_trampoline, %function
bb_query_clear_all_trampoline:
    push    {r0, r1, r2, r3, r12, lr}
    bl      bb_reset_all
#ifdef BB_WITH_SCREEN_LOCK
    bl      screen_lock_on_disk_mode
#endif
#ifdef BB_WITH_SEARCH
    bl      search_on_disk_mode
#endif
    pop     {r0, r1, r2, r3, r12, lr}
    push    {r3, r4, r5, r6, r7, lr}
    b       FW_A_000CC98C

    .global bb_same_view_trampoline
    .type bb_same_view_trampoline, %function
bb_same_view_trampoline:
    mov     r6, r0
    cmp     r6, #0
    beq     .Lbb_sv_normal
    cmp     r6, r7
    bne     .Lbb_sv_normal
    ldr     r1, [r6]
    ldr     r2, [r1, #0x90]
    add     r2, r2, r1
    mov     r0, r6
    mov     r1, #1
    mov     lr, pc
    mov     pc, r2
    mov     r0, r6
    bl      FW_A_0008C2DC
    b       FW_A_000D59E8
.Lbb_sv_normal:
    b       FW_A_000D59B4
