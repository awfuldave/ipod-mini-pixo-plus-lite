#include "../common/fw_addrs.h"
.syntax unified
.arch armv4t
.arm
.text
.balign 4

/* Hook 1: MusicUI::get_property (0x070FA8, orig: push {r4, r5, r6, r7, r8, r9, lr}).
 * Live inputs: r0=ui, r1=fourcc, r2=prop_id, r3=out_ptr. r12(ip) & CPSR dead.
 */
.global up_next_get_prop_hook
.type up_next_get_prop_hook, %function
up_next_get_prop_hook:
    ldr     ip, =0x000061F5
    cmp     r2, ip
    addne   ip, ip, #9
    cmpne   r2, ip
    beq     up_next_get_prop
    push    {r4, r5, r6, r7, r8, r9, lr}
    ldr     pc, =FW_A_00070FAC
.size up_next_get_prop_hook, .-up_next_get_prop_hook

/* Hook 2: MusicUI::get_indexed_property (0x06C350, orig: push {r4, r5, r6, r7, r8, lr}).
 * Live inputs: r0=ui, r1=fourcc, r2=prop_id, r3=row_idx, [sp,#0]=out_ptr.
 * Zero stack touch before branch so [sp,#0] remains 5th AAPCS arg for C callee.
 */
.global up_next_get_indexed_prop_hook
.type up_next_get_indexed_prop_hook, %function
up_next_get_indexed_prop_hook:
    sub     ip, r2, #0x6100
    subs    ip, ip, #0xF6
    cmp     ip, #1
    bls     up_next_get_indexed_prop
    push    {r4, r5, r6, r7, r8, lr}
    ldr     pc, =FW_A_0006C354
.size up_next_get_indexed_prop_hook, .-up_next_get_indexed_prop_hook

/* Hook 3: MusicUI::on_track_changed tail (0x0D96CC, orig: mov r0, r4).
 * Live: r4=ui. r0..r3, ip, lr, CPSR dead after virtual notify at 0x0D96C8.
 */
.global up_next_ui_refresh_hook
.type up_next_ui_refresh_hook, %function
up_next_ui_refresh_hook:
    mov     r0, r4
    bl      up_next_on_track_changed
    mov     r0, r4
    ldr     pc, =FW_A_000D96D0
.size up_next_ui_refresh_hook, .-up_next_ui_refresh_hook

#ifndef UP_NEXT_WITH_NP_SPOKEN_META
/* Hook 4: MusicUI::on_playback_tick (0x0CAAE0 2G / 0x0CA948 1G, orig: push {r3, r4, r5, lr}).
 * Live input: r0=ui. Wakes/arms Playing Queue foreground 1000 ms timer if inactive.
 */
.global up_next_tick_hook
.type up_next_tick_hook, %function
up_next_tick_hook:
    push    {r0, r1, r2, r3, ip, lr}
    bl      up_next_on_playback_active
    pop     {r0, r1, r2, r3, ip, lr}
    push    {r3, r4, r5, lr}
    ldr     pc, =FW_A_000CAAE4
.size up_next_tick_hook, .-up_next_tick_hook
#endif

#if !defined(UP_NEXT_WITH_BT_ACCESSORY) && !defined(UP_NEXT_WITH_SLEEP_EOT)
/* Standalone Hook 5: App::do_sleep_expire (0x0CA444 2G / 0x0CA2AC 1G, orig: push {r4, lr}). */
.global up_next_do_sleep_hook
.type up_next_do_sleep_hook, %function
up_next_do_sleep_hook:
    push    {r0, r1, r2, r3, ip, lr}
    bl      up_next_on_sleep
    pop     {r0, r1, r2, r3, ip, lr}
    push    {r4, lr}
    ldr     pc, =FW_A_000CA448
.size up_next_do_sleep_hook, .-up_next_do_sleep_hook
#endif
.ltorg
