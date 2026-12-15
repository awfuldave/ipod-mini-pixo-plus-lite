#include "../common/fw_addrs.h"
.syntax unified
.arch armv4t
.arm
.text
.balign 4

/* BatteryWidget::select_child_index unified path (0x03BEB4, orig: push {r3, r4, r5, lr}).
 * Resolves MediaUI service from widget->mgr[+0x14], then passes (ui, HALF(widget, 0x1C))
 * to header_battery_select so 24-child View 0x334A uses 21..23 while 3-child View 0x334B
 * keeps stock 0..2 indices. Releases 0x03BEE8 and 0x03BF48 back to stock.
 */
.global header_battery_select_hook
.type header_battery_select_hook, %function
header_battery_select_hook:
    push {r3, r4, r5, lr}
    movs r4, r0
    beq .Lhb_sel_fallback
    ldr r0, [r4, #0x14]
    cmp r0, #0
    beq .Lhb_sel_fallback
    ldr r2, [r0]
    ldr r3, [r2, #0x10]
    add r2, r3, r2
    mov r1, #0x3300
    mov lr, pc
    mov pc, r2
    movs r5, r0
    beq .Lhb_sel_fallback
    mov r0, r5
    ldrh r1, [r4, #0x1C]
    bl header_battery_select
    pop {r3, r4, r5, pc}
.Lhb_sel_fallback:
    mov r0, #21
    pop {r3, r4, r5, pc}
.size header_battery_select_hook, .-header_battery_select_hook
.ltorg

/* BatteryWidget::update_all per-widget selection (0x0DA800, orig: push {r3, r4, r5, r6, r7, lr}).
 * Evaluates 0x03BEB4 per active cls=0x4980 instance in 0x1041F134 so View 0x334A (21..23)
 * and View 0x334B (0..2) each receive their own child index.
 */
.global header_battery_update_all_hook
.type header_battery_update_all_hook, %function
header_battery_update_all_hook:
    push {r4, lr}
    bl header_battery_update_all
    pop {r4, pc}
.size header_battery_update_all_hook, .-header_battery_update_all_hook
.ltorg

/* MediaUI::notify_battery_props entry (0x099D4C, orig: push {r4, lr}).
 * Suppresses redundant 30s dirty-rect invalidations when unplugged state is unchanged.
 */
.global header_battery_notify_entry_hook
.type header_battery_notify_entry_hook, %function
header_battery_notify_entry_hook:
    push {r4, lr}
    mov r4, r0
    bl header_battery_poll_gate
    cmp r0, #0
    popeq {r4, pc}
    mov r0, r4
    ldr pc, =FW_A_00099D50
.size header_battery_notify_entry_hook, .-header_battery_notify_entry_hook
.ltorg

/* MediaUI::notify_battery_props tail (0x099DB8, orig: b 0x0D8C88).
 * Broadcasts ('Str ', 0x61B1) whenever header % is enabled, then chains to about_battery or 0x0D8C88.
 */
.global header_battery_notify_tail_hook
.type header_battery_notify_tail_hook, %function
header_battery_notify_tail_hook:
    push {r4, lr}
    mov r4, r0
    bl header_battery_is_enabled
    cmp r0, #0
    beq .Lhb_notify_next
    mov r0, r4
    ldr r1, [r0]
    ldr r2, [r1, #0x48]
    add r3, r2, r1
    ldr r1, =0x53747220
    ldr r2, =0x000061B1
    mov lr, pc
    mov pc, r3
.Lhb_notify_next:
#if defined(HEADER_BATTERY_NEXT_ABOUT_BATTERY)
    mov r0, r4
    bl header_battery_sync_about
    mov r0, r4
    pop {r4, lr}
    b about_battery_notify_hook
#else
    mov r0, r4
    pop {r4, lr}
    ldr pc, =FW_A_000D8C88
#endif
.size header_battery_notify_tail_hook, .-header_battery_notify_tail_hook
.ltorg

/* MediaUI::get_property default exit (0x071710, orig: mov r7, #0).
 * Live: lr=prop_id, r1=tag, r4=out, r5=ui, r6=ui+0x1520, r7=1.
 * Non-match touches only r12.
 */
.global header_battery_media_get_hook
.type header_battery_media_get_hook, %function
header_battery_media_get_hook:
    ldr r12, =0x000061B1
    cmp lr, r12
    bne .Lhb_media_next
    ldr r12, =0x53747220
    cmp r1, r12
    bne .Lhb_media_next
    mov r0, r5
    mov r1, r6
    bl header_battery_format
    cmp r4, #0
    strne r6, [r4]
    ldr pc, =FW_A_00071714
.Lhb_media_next:
#if defined(HEADER_BATTERY_NEXT_ABOUT_BATTERY)
    b about_battery_get_prop_hook
#else
    mov r7, #0
    ldr pc, =FW_A_00071714
#endif
.size header_battery_media_get_hook, .-header_battery_media_get_hook
.ltorg

/* Settings::get_property default exit (0x070A30, orig: mov r0, #0).
 * Live: r5=settings, r1=tag, r2=prop_id, r4=out.
 * Non-match touches only r12.
 */
.global header_battery_settings_get_hook
.type header_battery_settings_get_hook, %function
header_battery_settings_get_hook:
    ldr r12, =0x000061B0
    cmp r2, r12
    bne .Lhb_sget_next
    ldr r12, [r5, #0x58]
    mov r11, #0
    cmp r12, #0
    ldrne r12, [r12]
    cmpne r12, #0
    beq .Lhb_sget_val
    ldr r3, =0x00000B43
    ldrb r11, [r12, r3]
.Lhb_sget_val:
    tst r11, #1
    ldr r11, =0x000027A2
    subne r11, r11, #1
    ldr r12, =0x70724944
    cmp r1, r12
    ldreq pc, =FW_A_00070440
    ldr r12, =0x53747220
    cmp r1, r12
    ldreq pc, =FW_A_000709DC
    ldr pc, =FW_A_00070A28
.Lhb_sget_next:
#if defined(HEADER_BATTERY_NEXT_ABOUT_BATTERY)
    ldr r12, =0x000061B1
    cmp r2, r12
    bne .Lhb_sget_chain
    ldr r12, =0x70724944
    cmp r1, r12
    ldrne pc, =FW_A_00070A28
    push {r0-r3, r12, lr}
    mov r0, r5
    bl header_battery_about_show_row
    mov r11, r0
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_00070440
.Lhb_sget_chain:
#endif
#if defined(HEADER_BATTERY_NEXT_COMPILATIONS)
    b compilations_settings_get_hook
#else
    mov r0, #0
    ldr pc, =FW_A_00070A34
#endif
.size header_battery_settings_get_hook, .-header_battery_settings_get_hook
.ltorg

/* Settings::set_property default exit (0x0C5EA8, orig: mov r8, #0).
 * Live: r4=settings, r1=tag, r5=val_ptr, r6=prop_id, r8=ret.
 * Non-match touches only r12.
 */
.global header_battery_settings_set_hook
.type header_battery_settings_set_hook, %function
header_battery_settings_set_hook:
    ldr r12, =0x000061B0
    cmp r6, r12
    bne .Lhb_sset_next
    push {r0-r3, r12, lr}
    mov r0, r4
    mov r2, r5
    bl header_battery_set
    mov r8, r0
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_000C5EAC
.Lhb_sset_next:
#if defined(HEADER_BATTERY_NEXT_COMPILATIONS)
    b compilations_settings_set_hook
#else
    mov r8, #0
    ldr pc, =FW_A_000C5EAC
#endif
.size header_battery_settings_set_hook, .-header_battery_settings_set_hook
.ltorg
