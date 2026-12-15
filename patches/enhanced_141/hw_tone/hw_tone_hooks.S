#include "../common/fw_addrs.h"

.syntax unified
.arch armv4t
.arm
.text
.balign 4

/* Hook 1: PP5022 COP PCM Post-Convert stage (0x151424, orig: bl 0x00020C90).
 * Live: r0=r4=queue, r5=bytes (post-gapless, post-0x10AB08 stereo expansion).
 * Lock-free fast bypass exits straight to 0x00020C90 when EQ is Flat (and
 * IEM is inactive or HP is unplugged). HW EQ stays active on Dock Line Out!
 */
.global hw_tone_pcm_hook
.type hw_tone_pcm_hook, %function
hw_tone_pcm_hook:
    ldr     r12, =g_tone_cfg
    ldr     r12, [r12]
    cmp     r12, #0
    ldreq   pc, =FW_A_00020C90
    push    {r0-r3, r12, lr}
    mov     r1, r5
    mov     r2, r12
    mov     r3, #0
    bl      hw_tone_process_pcm
    pop     {r0-r3, r12, lr}
    ldr     pc, =FW_A_00020C90
.ltorg
.size hw_tone_pcm_hook, .-hw_tone_pcm_hook

/* Hook 2: FW_OUTPUT_STOP entry (0x14E8B8, orig: push {r4, r5, r6, lr}).
 * Increments uncached g_tone_reset_seq on stop/flush/in-track seek without
 * touching r0..r3 or CPSR. Seamless gapless never stops I2S (never hits this).
 */
.global hw_tone_output_stop_hook
.type hw_tone_output_stop_hook, %function
hw_tone_output_stop_hook:
    push    {r4, r5, r6, lr}
    ldr     r4, =g_tone_reset_seq
    ldr     r5, [r4]
    add     r5, r5, #1
    str     r5, [r4]
    ldr     pc, =FW_A_0014E8BC
.ltorg
.size hw_tone_output_stop_hook, .-hw_tone_output_stop_hook

/* Hook 3: reset_output_pointers (0x13B504, orig: ldr r1, [pc, #16] -> 0x4001DEAC).
 * Increments uncached g_tone_reset_seq on cold/non-gapless start using dead
 * scratch r0, r1, loads exact literal 0x4001DEAC, and resumes at 0x0013B508.
 * Seamless same-rate gapless (0x10A024) jumps past 0x13B504 for zero click!
 */
.global hw_tone_reset_outptrs_hook
.type hw_tone_reset_outptrs_hook, %function
hw_tone_reset_outptrs_hook:
    ldr     r0, =g_tone_reset_seq
    ldr     r1, [r0]
    add     r1, r1, #1
    str     r1, [r0]
    ldr     r1, =FW_RESET_OUTPTRS_IRAM_ADDR
    ldr     pc, =FW_A_0013B508
.ltorg
.size hw_tone_reset_outptrs_hook, .-hw_tone_reset_outptrs_hook

/* Hook 4: Preferences::load sole epilogue (0x0AF228, orig: pop {r4, r5, r6, pc}).
 * Live: r4=prefs wrapper base. Syncs persisted prefs[0xB3D..0xB3E] to g_tone_cfg/bank.
 */
.global hw_tone_prefs_load_hook
.type hw_tone_prefs_load_hook, %function
hw_tone_prefs_load_hook:
    mov r0, r4
    bl hw_tone_sync_prefs
    mov r0, #1
    pop {r4, r5, r6, pc}
.size hw_tone_prefs_load_hook, .-hw_tone_prefs_load_hook

/* Hook 5: Preferences::reset_defaults epilogue (0x088CCC, orig: pop {r3, r4, r5, pc}).
 * Live: r4 = prefs + 8 (0xB3C-byte data struct). Zeroes prefs[0xB3D..0xB3E] at
 * [r4, #0xB35..0xB36] and sets g_tone_cfg = 0.
 */
.global hw_tone_prefs_reset_hook
.type hw_tone_prefs_reset_hook, %function
hw_tone_prefs_reset_hook:
    mov r12, #0
    strb r12, [r4, #0xB35]
    strb r12, [r4, #0xB36]
    mov r0, #0
    bl hw_tone_sync_prefs
    pop {r3, r4, r5, pc}
.size hw_tone_prefs_reset_hook, .-hw_tone_prefs_reset_hook

/* Hook 6: Settings::get_property default exit (0x070A30, orig: mov r0, #0).
 * Live: r5=settings, r1=tag, r2=prop_id, r4=out. Non-match touches only r12.
 */
.global hw_tone_settings_get_hook
.type hw_tone_settings_get_hook, %function
hw_tone_settings_get_hook:
    ldr r12, =0x000061E0
    sub r12, r2, r12
    cmp r12, #4
    bhi .Lht_sget_next
    sub sp, sp, #8
    push {r0-r3, r11, lr}
    mov r0, r5
    mov r1, r2
    add r2, sp, #24
    add r3, sp, #28
    bl hw_tone_get
    mov r12, r0
    pop {r0-r3, r11, lr}
    ldr r11, [sp]
    ldr r2, [sp, #4]
    add sp, sp, #8
    cmp r12, #2
    beq .Lht_sget_dyn
    ldr r12, =0x70724944
    cmp r1, r12
    ldreq pc, =FW_A_00070440
    ldr r12, =0x53747220
    cmp r1, r12
    ldreq pc, =FW_A_000709DC
    ldr pc, =FW_A_00070A28
.Lht_sget_dyn:
    ldr r12, =0x53747220
    cmp r1, r12
    bne .Lht_sget_prid
    mov r0, r2
    ldr pc, =FW_A_00070A20
.Lht_sget_prid:
    ldr r12, =0x70724944
    cmp r1, r12
    ldreq pc, =FW_A_00070440
    ldr pc, =FW_A_00070A28
.Lht_sget_next:
#if defined(HW_TONE_NEXT_JACK_RESUME)
    b jack_resume_settings_get_hook
#elif defined(HW_TONE_NEXT_HEADER_BATTERY)
    b header_battery_settings_get_hook
#else
    mov r0, #0
    ldr pc, =FW_A_00070A34
#endif
.size hw_tone_settings_get_hook, .-hw_tone_settings_get_hook
.ltorg

/* Hook 7: Settings::set_property default exit (0x0C5EA8, orig: mov r8, #0).
 * Live: r4=settings, r1=tag, r5=val_ptr, r6=prop_id, r8=ret. Non-match touches only r12.
 */
.global hw_tone_settings_set_hook
.type hw_tone_settings_set_hook, %function
hw_tone_settings_set_hook:
    ldr r12, =0x000061E1
    sub r12, r6, r12
    cmp r12, #4
    bhi .Lht_sset_next
    push {r0-r3, r12, lr}
    mov r0, r4
    mov r2, r6
    mov r3, r5
    bl hw_tone_set
    mov r8, r0
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_000C5EAC
.Lht_sset_next:
#if defined(HW_TONE_NEXT_JACK_RESUME)
    b jack_resume_settings_set_hook
#elif defined(HW_TONE_NEXT_HEADER_BATTERY)
    b header_battery_settings_set_hook
#else
    mov r8, #0
    ldr pc, =FW_A_000C5EAC
#endif
.size hw_tone_settings_set_hook, .-hw_tone_settings_set_hook
.ltorg
