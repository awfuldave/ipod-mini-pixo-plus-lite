#include "../common/fw_addrs.h"
    .syntax unified
    .arch armv4t
    .arm
    .text
    .balign 4

#ifdef DISPLAY_OPTS_WITH_ALBUM_VIEW
/* Hook 1: ViewMgr::init_views epilogue (0x0492D8, orig: ldr r0, [r4, #24]).
 * Live: r4 = ViewMgr*, [r4, #24] = root View* (View 0x2501 tree already built).
 */
    .global np_layout_init_hook
    .type np_layout_init_hook, %function
np_layout_init_hook:
    mov     r0, r4
    bl      display_opts_on_view_ready
    ldr     r0, [r4, #24]
    pop     {r3, r4, r5, pc}
    .ltorg
    .size np_layout_init_hook, .-np_layout_init_hook

/* Hook 2: ViewMgr::reload_views entry (0x0DC3D4, orig: push {r4, lr}).
 * Wraps Language-change reload so 2-Line mode is re-applied after SDRAM reset.
 */
    .global np_layout_reload_hook
    .type np_layout_reload_hook, %function
np_layout_reload_hook:
    push    {r4, lr}
    mov     r4, r0
    adr     lr, .Lnp_reload_done
    push    {r4, lr}
    ldr     pc, =FW_A_000DC3D8
.Lnp_reload_done:
    mov     r0, r4
    bl      display_opts_on_view_ready
    pop     {r4, pc}
    .ltorg
    .size np_layout_reload_hook, .-np_layout_reload_hook
#endif

#ifdef DISPLAY_OPTS_WITH_MENU_SCROLL
/* Hook 3: ScrollingTextView::draw entry (0x05948C, orig: push {r4-r9, lr}).
 * When Text Speed == Off (mode 4) and [this, #0xE4] == 1250 (menu profile) or
 * 5000 (Now Playing profile), tail-branches directly to stock TextView::draw
 * (0x059798) for static '...' truncation.
 */
    .global menu_scroll_draw_hook
    .type menu_scroll_draw_hook, %function
menu_scroll_draw_hook:
    ldr     r12, =g_display_opts
    ldr     r12, [r12]
    lsr     r12, r12, #1
    and     r12, r12, #7
    cmp     r12, #4
    bne     .Lms_draw_normal
    push    {r1}
    ldr     r12, [r0, #0xE4]
    ldr     r1, =1250
    cmp     r12, r1
    ldrne   r1, =5000
    cmpne   r12, r1
    pop     {r1}
    ldreq   pc, =FW_A_00059798
.Lms_draw_normal:
    push    {r4, r5, r6, r7, r8, r9, lr}
    ldr     pc, =FW_A_00059490
    .ltorg
    .size menu_scroll_draw_hook, .-menu_scroll_draw_hook

/* Hook 4: ScrollingTextView::schedule_timer (0x0CB914, orig: mov r0, r5).
 * Routes menu rows (dwell == 1250) and Now Playing lines (dwell == 5000) through
 * display_opts_sched_menu(this, is_pause) and exits at 0x000CB96C; any other
 * dwell profile passes untouched to 0x000CB918.
 */
    .global menu_scroll_sched_hook
    .type menu_scroll_sched_hook, %function
menu_scroll_sched_hook:
    ldr     r12, [r4, #0xE4]
    ldr     r0, =1250
    cmp     r12, r0
    ldrne   r0, =5000
    cmpne   r12, r0
    movne   r0, r5
    ldrne   pc, =FW_A_000CB918
    mov     r0, r4
    mov     r1, r5
    bl      display_opts_sched_menu
    ldr     pc, =FW_A_000CB96C
    .ltorg
    .size menu_scroll_sched_hook, .-menu_scroll_sched_hook
#endif

/* Hook 5: Preferences::load sole epilogue (0x0AF228, orig: pop {r4, r5, r6, pc}).
 * Live: r4 = prefs base. Sanitizes prefs[0xB22] and syncs g_display_opts.
 */
    .global display_opts_prefs_load_hook
    .type display_opts_prefs_load_hook, %function
display_opts_prefs_load_hook:
    push    {r0-r3, r12, lr}
    mov     r0, r4
    bl      display_opts_sync_prefs
    pop     {r0-r3, r12, lr}
#if   defined(DISPLAY_OPTS_NEXT_PREFS_HW_TONE)
    b       hw_tone_prefs_load_hook
#else
    mov     r0, #1
    pop     {r4, r5, r6, pc}
#endif
    .ltorg
    .size display_opts_prefs_load_hook, .-display_opts_prefs_load_hook

/* Hook 6: Preferences::reset_defaults epilogue (0x088CCC, orig: pop {r3, r4, r5, pc}).
 * Live: r4 = prefs + 8 -> [r4, #0xB1A] == prefs[0xB22]. Preserves 0xB21/0xB23/0xB38.
 */
    .global display_opts_prefs_reset_hook
    .type display_opts_prefs_reset_hook, %function
display_opts_prefs_reset_hook:
    mov     r12, #0
    strb    r12, [r4, #0xB1A]
#ifdef DISPLAY_OPTS_WITH_COMPILATIONS
    strb    r12, [r4, #0xB31]       /* prefs[0xB39]: Compilations back to On */
    strb    r12, [r4, #0xB32]       /* prefs[0xB3A..0xB3B]: every Music menu item shown */
    strb    r12, [r4, #0xB33]
#endif
    push    {r0-r3, r12, lr}
    bl      display_opts_reset_prefs
    pop     {r0-r3, r12, lr}
#if   defined(DISPLAY_OPTS_NEXT_PREFS_HW_TONE)
    b       hw_tone_prefs_reset_hook
#else
    pop     {r3, r4, r5, pc}
#endif
    .ltorg
    .size display_opts_prefs_reset_hook, .-display_opts_prefs_reset_hook

/* Hook 7: Settings::get_property default exit (0x070A30, orig: mov r0, #0).
 * Handles 0x61BE (Now Playing) and/or 0x61BF (Menu Scroll), else chains downstream.
 */
    .global display_opts_settings_get_hook
    .type display_opts_settings_get_hook, %function
display_opts_settings_get_hook:
#if defined(DISPLAY_OPTS_WITH_ALBUM_VIEW) && defined(DISPLAY_OPTS_WITH_MENU_SCROLL)
    ldr     r12, =0x000061BE
    sub     r12, r2, r12
    cmp     r12, #1
    bhi     .Ldo_sget_next
#elif defined(DISPLAY_OPTS_WITH_ALBUM_VIEW)
    ldr     r12, =0x000061BE
    cmp     r2, r12
    bne     .Ldo_sget_next
#elif defined(DISPLAY_OPTS_WITH_MENU_SCROLL)
    ldr     r12, =0x000061BF
    cmp     r2, r12
    bne     .Ldo_sget_next
#else
    b       .Ldo_sget_next
#endif
    push    {r0-r3, r12, lr}
    mov     r0, r5
    mov     r1, r2
    bl      display_opts_get
    mov     r11, r0
    pop     {r0-r3, r12, lr}
    ldr     r12, =0x70724944
    cmp     r1, r12
    ldreq   pc, =FW_A_00070440
    ldr     r12, =0x53747220
    cmp     r1, r12
    ldreq   pc, =FW_A_000709DC
    ldr     pc, =FW_A_00070A28
.Ldo_sget_next:
#if   defined(DISPLAY_OPTS_NEXT_ARTIST_CHRONO)
    b       artist_chrono_settings_get_hook
#elif defined(DISPLAY_OPTS_NEXT_HW_TONE)
    b       hw_tone_settings_get_hook
#elif defined(DISPLAY_OPTS_NEXT_JACK_RESUME)
    b       jack_resume_settings_get_hook
#elif defined(DISPLAY_OPTS_NEXT_HEADER_BATTERY)
    b       header_battery_settings_get_hook
#else
    mov     r0, #0
    ldr     pc, =FW_A_00070A34
#endif
    .ltorg
    .size display_opts_settings_get_hook, .-display_opts_settings_get_hook

/* Hook 8: Settings::set_property default exit (0x0C5EA8, orig: mov r8, #0).
 * Handles 0x61BE (Now Playing) and/or 0x61BF (Menu Scroll), else chains downstream.
 */
    .global display_opts_settings_set_hook
    .type display_opts_settings_set_hook, %function
display_opts_settings_set_hook:
#if defined(DISPLAY_OPTS_WITH_ALBUM_VIEW) && defined(DISPLAY_OPTS_WITH_MENU_SCROLL)
    ldr     r12, =0x000061BE
    sub     r12, r6, r12
    cmp     r12, #1
    bhi     .Ldo_sset_next
#elif defined(DISPLAY_OPTS_WITH_ALBUM_VIEW)
    ldr     r12, =0x000061BE
    cmp     r6, r12
    bne     .Ldo_sset_next
#elif defined(DISPLAY_OPTS_WITH_MENU_SCROLL)
    ldr     r12, =0x000061BF
    cmp     r6, r12
    bne     .Ldo_sset_next
#else
    b       .Ldo_sset_next
#endif
    push    {r0-r3, r12, lr}
    mov     r0, r4
    mov     r2, r6
    mov     r3, r5
    bl      display_opts_set
    mov     r8, r0
    pop     {r0-r3, r12, lr}
    ldr     pc, =FW_A_000C5EAC
.Ldo_sset_next:
#if   defined(DISPLAY_OPTS_NEXT_ARTIST_CHRONO)
    b       artist_chrono_settings_set_hook
#elif defined(DISPLAY_OPTS_NEXT_HW_TONE)
    b       hw_tone_settings_set_hook
#elif defined(DISPLAY_OPTS_NEXT_JACK_RESUME)
    b       jack_resume_settings_set_hook
#elif defined(DISPLAY_OPTS_NEXT_HEADER_BATTERY)
    b       header_battery_settings_set_hook
#else
    mov     r8, #0
    ldr     pc, =FW_A_000C5EAC
#endif
    .ltorg
    .size display_opts_settings_set_hook, .-display_opts_settings_set_hook
