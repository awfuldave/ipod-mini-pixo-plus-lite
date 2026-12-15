#include "../common/fw_addrs.h"
.syntax unified
.arch armv4t
.arm
.text
.balign 4

/* Hook 1: MediaUI::on_headphone_jack_change (0x07AA6C, orig: push {r4, lr}).
 * Live ABI from 0x07DF54: r0=ui, r1=inserted (0|1).
 */
.global jack_resume_jack_hook
.type jack_resume_jack_hook, %function
jack_resume_jack_hook:
    b jack_resume_on_jack
.size jack_resume_jack_hook, .-jack_resume_jack_hook

/* Hook 2: AudioPlayer::toggle_pause (0x0A2E00, orig: push {r3, r4, r5, r6, r7, lr}).
 * Zero-clobber byte-lane clear of g_jack_paused[0] (JP_PAUSED) before displaced push +4.
 */
.global jack_resume_toggle_pause_hook
.type jack_resume_toggle_pause_hook, %function
jack_resume_toggle_pause_hook:
    push {r0, r1}
    ldr r0, =g_jack_paused
    mov r1, #0
    strb r1, [r0]
    pop {r0, r1}
    push {r3, r4, r5, r6, r7, lr}
    ldr pc, =FW_A_000A2E04
.size jack_resume_toggle_pause_hook, .-jack_resume_toggle_pause_hook

/* Hook 3: AudioPlayer::play_item (0x0A2EC0, orig: push {r4-r11, lr}).
 * Zero-clobber byte-lane clear of g_jack_paused[0] (JP_PAUSED) before displaced push +4.
 */
.global jack_resume_play_item_hook
.type jack_resume_play_item_hook, %function
jack_resume_play_item_hook:
    push {r0, r1}
    ldr r0, =g_jack_paused
    mov r1, #0
    strb r1, [r0]
    pop {r0, r1}
    push {r4, r5, r6, r7, r8, r9, sl, fp, lr}
    ldr pc, =FW_A_000A2EC4
.size jack_resume_play_item_hook, .-jack_resume_play_item_hook

/* Hook 4: AudioPlayer::stop (0x0A410C, orig: push {r3, r4, r5, lr}).
 * Zero-clobber byte-lane clear of g_jack_paused[0] (JP_PAUSED) before displaced push +4.
 */
.global jack_resume_stop_hook
.type jack_resume_stop_hook, %function
jack_resume_stop_hook:
    push {r0, r1}
    ldr r0, =g_jack_paused
    mov r1, #0
    strb r1, [r0]
    pop {r0, r1}
    push {r3, r4, r5, lr}
    ldr pc, =FW_A_000A4110
.size jack_resume_stop_hook, .-jack_resume_stop_hook
.ltorg

/* Hook 5: Settings::get_property default exit (0x070A30, orig: mov r0, #0).
 * Live: r5=settings, r1=tag, r2=prop_id, r4=out. Non-match touches only r12.
 */
.global jack_resume_settings_get_hook
.type jack_resume_settings_get_hook, %function
jack_resume_settings_get_hook:
    ldr r12, =0x000061DC
    cmp r2, r12
    bne .Ljr_sget_next
    ldr r12, [r5, #0x58]
    mov r11, #0
    cmp r12, #0
    ldrne r12, [r12]
    cmpne r12, #0
    beq .Ljr_sget_map
    ldr r3, =0x00000B3F
    ldrb r11, [r12, r3]
    cmp r11, #3
    movcs r11, #0
.Ljr_sget_map:
    cmp r11, #0
    ldreq r11, =0x000061DD
    beq .Ljr_sget_tag
    cmp r11, #1
    ldreq r11, =0x000061DE
    ldrne r11, =0x000027A2
.Ljr_sget_tag:
    ldr r12, =0x70724944
    cmp r1, r12
    ldreq pc, =FW_A_00070440
    ldr r12, =0x53747220
    cmp r1, r12
    ldreq pc, =FW_A_000709DC
    ldr pc, =FW_A_00070A28
.Ljr_sget_next:
#if defined(JACK_RESUME_NEXT_HEADER_BATTERY)
    b header_battery_settings_get_hook
#else
    mov r0, #0
    ldr pc, =FW_A_00070A34
#endif
.size jack_resume_settings_get_hook, .-jack_resume_settings_get_hook

/* Hook 6: Settings::set_property default exit (0x0C5EA8, orig: mov r8, #0).
 * Live: r4=settings, r1=tag, r5=val_ptr, r6=prop_id, r8=ret. Non-match touches only r12.
 */
.global jack_resume_settings_set_hook
.type jack_resume_settings_set_hook, %function
jack_resume_settings_set_hook:
    ldr r12, =0x000061DC
    cmp r6, r12
    bne .Ljr_sset_next
    push {r0-r3, r12, lr}
    mov r0, r4
    mov r2, r5
    bl jack_resume_set
    mov r8, r0
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_000C5EAC
.Ljr_sset_next:
#if defined(JACK_RESUME_NEXT_HEADER_BATTERY)
    b header_battery_settings_set_hook
#else
    mov r8, #0
    ldr pc, =FW_A_000C5EAC
#endif
.size jack_resume_settings_set_hook, .-jack_resume_settings_set_hook
.ltorg

/* Hook 7: Headphone monitor thread debounce (0x14FD94, orig: bl 0x00106860).
 * Live IN: r5=0x10419760. Live OUT to 0x14FDB4: r4=confirmed_hp (0|1), r5=0x10419760.
 */
.global jack_resume_monitor_hook
.type jack_resume_monitor_hook, %function
jack_resume_monitor_hook:
    bl jack_resume_debounce
    mov r4, r0
    ldr pc, =FW_A_0014FDB4
.size jack_resume_monitor_hook, .-jack_resume_monitor_hook
.ltorg

/* Hook 8: Headphone monitor sensor post (0x14FDE0, orig: bl 0x00099C64).
 * Live IN: r0=12, r4=confirmed_hp (0|1), r5=0x10419760, lr=0x0014FDE4.
 */
.global jack_resume_post_hook
.type jack_resume_post_hook, %function
jack_resume_post_hook:
    mov r0, r4
    b jack_resume_post_sensor
.size jack_resume_post_hook, .-jack_resume_post_hook

/* Hook 9: MediaUI 500 ms timer reconcile (0x07D0D4, orig: bl 0x0003EAA4).
 * Live IN: r0=ui, r4=ui, r5=ui+0x1000, lr=0x0007D0D8.
 */
.global jack_resume_reconcile_hook
.type jack_resume_reconcile_hook, %function
jack_resume_reconcile_hook:
    b jack_resume_reconcile
.size jack_resume_reconcile_hook, .-jack_resume_reconcile_hook
.ltorg
