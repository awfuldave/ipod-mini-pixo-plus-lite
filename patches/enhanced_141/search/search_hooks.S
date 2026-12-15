#include "../common/fw_addrs.h"
    .syntax unified
    .arch armv4t
    .arm
    .text
    .balign 4

/* Hook 1: Settings::get_property default exit (0x070A30 2G / 0x0706FC 1G).
 * Live inputs: r5=settings, r1=tag, r2=prop_id, r4=out_ptr.
 * Non-match touches ONLY r12 (ip).
 * - 0x612B (Settings->Main Menu pin) / 0x6124 -> Settings::get_prop_home_bool (key=0x6124)
 * - 0x6126..0x612F (excl 0x612B) when tag == 'prID' -> search_vm_action(prop_id) -> 0x070440
 */
    .global search_settings_get_hook
    .type search_settings_get_hook, %function
search_settings_get_hook:
    ldr     r12, =0x0000612B
    cmp     r2, r12
    subne   r12, r12, #7                /* 0x00006124 */
    cmpne   r2, r12
    beq     .Lsrch_sget_home_pin

    sub     r12, r2, #0x6100
    sub     r12, r12, #0x26
    cmp     r12, #9                     /* 0x6126..0x612F (0x612B already handled above) */
    bhi     .Lsrch_sget_next

    ldr     r12, =0x70724944            /* 'prID' */
    cmp     r1, r12
    ldrne   pc, =FW_A_00070A28
    push    {r0-r3, r12, lr}
    mov     r0, r2
    bl      search_vm_action
    mov     r11, r0
    pop     {r0-r3, r12, lr}
    ldr     pc, =FW_A_00070440

.Lsrch_sget_home_pin:
    ldr     r2, =0x00006124
    ldr     r0, =0x70724944             /* 'prID' */
    ldr     r3, =0x53747220             /* 'Str ' */
    ldr     r11, =0x000027A2            /* 'Off' fallback */
    ldr     pc, =FW_A_0007099C

.Lsrch_sget_next:
#if defined(SEARCH_NEXT_SETTINGS_LYRICS)
    b       lyrics_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_HOLD_MENU)
    b       hold_menu_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_SCREEN_LOCK)
    b       screen_lock_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_STOPWATCH)
    b       stopwatch_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_DISPLAY_OPTS)
    b       display_opts_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_BT_ACC)
    b       bt_acc_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_IEM_AUDIO)
    b       iem_audio_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_ARTIST_CHRONO)
    b       artist_chrono_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_HW_TONE)
    b       hw_tone_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_JACK_RESUME)
    b       jack_resume_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_HEADER_BATTERY)
    b       header_battery_settings_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_SKIP_GUARD)
    b       skip_guard_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_MEDIA_ACTIONS)
    b       repeat_one_get_hook
#elif defined(SEARCH_NEXT_SETTINGS_ALARM_LIGHT)
    b       alarm_get_hook
#else
    mov     r0, #0
    ldr     pc, =FW_A_00070A34
#endif
    .ltorg
    .size search_settings_get_hook, .-search_settings_get_hook

/* Hook 2: Settings::set_property default exit (0x0C5EA8 2G / 0x0C5D10 1G).
 * Live inputs: r4=settings, r1=tag, r5=val_ptr, r6=prop_id, r8=ret.
 * Non-match touches ONLY r12 (ip).
 */
    .global search_settings_set_hook
    .type search_settings_set_hook, %function
search_settings_set_hook:
    ldr     r12, =0x0000612B
    cmp     r6, r12
    subne   r12, r12, #7                /* 0x00006124 */
    cmpne   r6, r12
    bne     .Lsrch_sset_next
    cmp     r5, #0
    moveq   r8, #0
    ldreq   pc, =FW_A_000C5EAC
    ldr     r6, =0x00006124
    mov     r8, #1
    ldr     pc, =FW_A_000C5E40
.Lsrch_sset_next:
#if defined(SEARCH_NEXT_SETTINGS_LYRICS)
    b       lyrics_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_HOLD_MENU)
    b       hold_menu_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_SCREEN_LOCK)
    b       screen_lock_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_STOPWATCH)
    b       stopwatch_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_DISPLAY_OPTS)
    b       display_opts_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_BT_ACC)
    b       bt_acc_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_IEM_AUDIO)
    b       iem_audio_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_ARTIST_CHRONO)
    b       artist_chrono_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_HW_TONE)
    b       hw_tone_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_JACK_RESUME)
    b       jack_resume_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_HEADER_BATTERY)
    b       header_battery_settings_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_SKIP_GUARD)
    b       skip_guard_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_MEDIA_ACTIONS)
    b       repeat_one_set_hook
#elif defined(SEARCH_NEXT_SETTINGS_ALARM_LIGHT)
    b       alarm_set_hook
#else
    mov     r8, #0
    ldr     pc, =FW_A_000C5EAC
#endif
    .ltorg
    .size search_settings_set_hook, .-search_settings_set_hook

/* Hook 3: BitmapView::paint RelVtableEdit hook (0x0212C4 2G / 0x020E44 1G).
 * Routes BitmapView 0x6129 (inside View 0x6123) to search_paint(view).
 */
    .global search_bmpview_paint_hook
    .type search_bmpview_paint_hook, %function
search_bmpview_paint_hook:
    ldrh    r12, [r0, #0x1C]
    sub     r12, r12, #0x6100
    cmp     r12, #0x29
    beq     search_paint
#if defined(SEARCH_NEXT_PAINT_LYRICS)
    b       lyrics_bmpview_paint_hook
#elif defined(SEARCH_NEXT_PAINT_STOPWATCH)
    b       stopwatch_bmpview_paint_hook
#elif defined(SEARCH_NEXT_PAINT_SCREEN_LOCK)
    b       screen_lock_bmpview_paint_hook
#else
    ldr     pc, =FW_A_000585B4
#endif
    .ltorg
    .size search_bmpview_paint_hook, .-search_bmpview_paint_hook

#if !defined(SEARCH_WITH_STOPWATCH) && !defined(SEARCH_WITH_SCREEN_LOCK)
/* Standalone Hook 4: Settings::home_mask default exit (0x068840 2G / 0x0684F4 1G). */
    .global search_home_mask_hook
    .type search_home_mask_hook, %function
search_home_mask_hook:
    add     r12, r0, #0x2500
    add     r12, r12, #0xF1
    sub     r12, r12, #0x6100
    cmp     r12, #0x24                  /* Phase 35: Search (0x6124 -> bit 27) */
    moveq   r0, #0x08000000
    moveq   pc, lr
    ldr     pc, =FW_A_00068954
    .ltorg
    .size search_home_mask_hook, .-search_home_mask_hook
#endif

#if !defined(SEARCH_WITH_BROWSE_BACKSTACK) && !defined(SEARCH_WITH_SCREEN_LOCK)
/* Standalone Hook 5: MusicQuery::clear_all (0x0CC988 2G / 0x0CC7F0 1G). */
    .global search_unmount_hook
    .type search_unmount_hook, %function
search_unmount_hook:
    push    {r0-r3, r12, lr}
    bl      search_on_disk_mode
    pop     {r0-r3, r12, lr}
    push    {r3, r4, r5, r6, r7, lr}
    ldr     pc, =FW_A_000CC98C
    .ltorg
    .size search_unmount_hook, .-search_unmount_hook
#endif

/* Zero-spill ARMv4T leaf: search_ascii_reject_u16(const u16 *s, u32 len, u32 q0)
 * Returns 0 iff s[0..len-1] is strictly ASCII < 0x80 with no halfword matching q0 ('a'..'z').
 * Returns 1 if any halfword >= 0x80, or (c | 0x20) == q0, so caller invokes full/slow matcher.
 */
    .global search_ascii_reject_u16
    .type search_ascii_reject_u16, %function
search_ascii_reject_u16:
    cmp     r1, #0
    moveq   r0, #0
    bxeq    lr
    tst     r0, #2
    beq     .Lsrch_rej_aligned
    ldrh    r3, [r0], #2
    cmp     r3, #0x7F
    bhi     .Lsrch_rej_hit
    orr     r3, r3, #0x20
    cmp     r3, r2
    beq     .Lsrch_rej_hit
    subs    r1, r1, #1
    moveq   r0, #0
    bxeq    lr
.Lsrch_rej_aligned:
    ldr     r12, =0xFF80FF80
    orr     r2, r2, r2, lsl #16
    subs    r1, r1, #2
    blt     .Lsrch_rej_tail
.Lsrch_rej_loop:
    ldr     r3, [r0], #4
    tst     r3, r12
    bne     .Lsrch_rej_hit
    eor     r3, r3, r2
    bic     r3, r3, #0x00200000
    tst     r3, #0x5F
    cmpne   r3, #0x100
    bls     .Lsrch_rej_hit
    subs    r1, r1, #2
    bge     .Lsrch_rej_loop
.Lsrch_rej_tail:
    adds    r1, r1, #2
    moveq   r0, #0
    bxeq    lr
    ldrh    r3, [r0]
    cmp     r3, #0x7F
    bhi     .Lsrch_rej_hit
    orr     r3, r3, #0x20
    cmp     r3, r2, lsr #16
    moveq   r0, #1
    movne   r0, #0
    bx      lr
.Lsrch_rej_hit:
    mov     r0, #1
    bx      lr
    .ltorg
    .size search_ascii_reject_u16, .-search_ascii_reject_u16
