#include "../common/fw_addrs.h"
.syntax unified
.arch armv4t
.arm
.text
.balign 4

/* Hook 1: build_named_index pre-unlock (0x048F58, orig: bl 0x000D8170).
 * Live: r0=[query+0xA70] (lock), r4=count, r5=query, r7=album_ids, r8=src_pl, [sp+#0x218]=mask.
 */
.global artist_chrono_album_index_hook
.type artist_chrono_album_index_hook, %function
artist_chrono_album_index_hook:
    ldr r1, [sp, #0x218]
    cmp r1, #2
    ldrne pc, =FW_A_000D8170
    cmp r4, #1
    ldrls pc, =FW_A_000D8170
    push {r0-r3, r12, lr}
    mov r0, r5
    mov r1, r8
    mov r2, r7
    mov r3, r4
    bl artist_chrono_sort_album_index
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_000D8170
.size artist_chrono_album_index_hook, .-artist_chrono_album_index_hook
.ltorg

/* Hook 2: build_songs_index pre-unlock (0x04A7DC, orig: bl 0x000D8170).
 * Live: r0=[query+0xA70] (lock), r4=query, r7=src_pl, r8=count, r9=items, [sp]=sort_order.
 */
.global artist_chrono_songs_index_hook
.type artist_chrono_songs_index_hook, %function
artist_chrono_songs_index_hook:
    ldr r1, [sp]
    cmp r1, #6
    ldrne pc, =FW_A_000D8170
    cmp r8, #1
    ldrls pc, =FW_A_000D8170
    push {r0-r3, r12, lr}
    mov r0, r4
    mov r1, r7
    mov r2, r9
    mov r3, r8
    bl artist_chrono_sort_songs_index
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_000D8170
.size artist_chrono_songs_index_hook, .-artist_chrono_songs_index_hook
.ltorg

/* Hook 3: playlist_copy_matching entry (0x047980, orig: push {r0-r11, lr}).
 * Live: r0=query, r1=src_pl, r2=sort_order, r3=filter_flag, [sp+0]=dst_pl.
 * Returns authentic 0x0D8170 return value in r0 via out_ret when handled.
 */
.global artist_chrono_copy_matching_hook
.type artist_chrono_copy_matching_hook, %function
artist_chrono_copy_matching_hook:
    cmp r2, #6
    bne .Lac_cm_orig
    sub sp, sp, #8
    push {r0-r3, r12, lr}
    mov r2, r3
    ldr r3, [sp, #32]
    add r12, sp, #24
    sub sp, sp, #8
    str r12, [sp]
    bl artist_chrono_copy_matching
    add sp, sp, #8
    cmp r0, #0
    beq .Lac_cm_fallback
    ldr r0, [sp, #24]
    add sp, sp, #4
    pop {r1-r3, r12, lr}
    add sp, sp, #8
    mov pc, lr
.Lac_cm_fallback:
    pop {r0-r3, r12, lr}
    add sp, sp, #8
.Lac_cm_orig:
    push {r0-r11, lr}
    ldr pc, =FW_A_00047984
.size artist_chrono_copy_matching_hook, .-artist_chrono_copy_matching_hook
.ltorg

/* Hook 4: playlist_copy_nth_matching entry (0x0463F8, orig: push {r3-r11, lr}).
 * Live: r0=query, r1=src_pl, r2=sort_order, r3=filter_flag, [sp+0]=n, [sp+4]=dst_pl.
 * Returns authentic 0x0D8170 return value in r0 via out_ret when handled.
 */
.global artist_chrono_copy_nth_hook
.type artist_chrono_copy_nth_hook, %function
artist_chrono_copy_nth_hook:
    cmp r2, #6
    bne .Lac_cn_orig
    sub sp, sp, #8
    push {r0-r3, r12, lr}
    ldr r2, [sp, #32]
    ldr r12, [sp, #36]
    add lr, sp, #24
    sub sp, sp, #8
    str r12, [sp]
    str lr, [sp, #4]
    bl artist_chrono_copy_nth
    add sp, sp, #8
    cmp r0, #0
    beq .Lac_cn_fallback
    ldr r0, [sp, #24]
    add sp, sp, #4
    pop {r1-r3, r12, lr}
    add sp, sp, #8
    mov pc, lr
.Lac_cn_fallback:
    pop {r0-r3, r12, lr}
    add sp, sp, #8
.Lac_cn_orig:
    push {r3-r11, lr}
    ldr pc, =FW_A_000463FC
.size artist_chrono_copy_nth_hook, .-artist_chrono_copy_nth_hook
.ltorg

/* Hook 5: Settings::get_property default exit (0x070A30, orig: mov r0, #0).
 * Live: r5=settings, r1=tag, r2=prop_id, r4=out, r6=settings+0x48, r8=0.
 * Non-match touches only r12 and CPSR, chaining down the 128-way Settings chain.
 */
.global artist_chrono_settings_get_hook
.type artist_chrono_settings_get_hook, %function
artist_chrono_settings_get_hook:
    ldr r12, =0x000061F0
    cmp r2, r12
    bne .Lac_sget_next
    ldr r12, [r5, #0x58]
    mov r11, #0
    cmp r12, #0
    ldrne r12, [r12]
    cmpne r12, #0
    beq .Lac_sget_map
    ldr r3, =0x00000B3C
    ldrb r11, [r12, r3]
.Lac_sget_map:
    cmp r11, #1
    ldreq r11, =0x000061F2
    beq .Lac_sget_done
    cmp r11, #2
    ldreq r11, =0x000061FC
    ldrne r11, =0x000061F1
.Lac_sget_done:
    ldr r12, =0x70724944
    cmp r1, r12
    ldreq pc, =FW_A_00070440
    ldr r12, =0x53747220
    cmp r1, r12
    ldreq pc, =FW_A_000709DC
    ldr pc, =FW_A_00070A28
.Lac_sget_next:
#if defined(ARTIST_CHRONO_NEXT_HW_TONE)
    b hw_tone_settings_get_hook
#elif defined(ARTIST_CHRONO_NEXT_JACK_RESUME)
    b jack_resume_settings_get_hook
#elif defined(ARTIST_CHRONO_NEXT_HEADER_BATTERY)
    b header_battery_settings_get_hook
#else
    mov r0, #0
    ldr pc, =FW_A_00070A34
#endif
.size artist_chrono_settings_get_hook, .-artist_chrono_settings_get_hook
.ltorg

/* Hook 6: Settings::set_property default exit (0x0C5EA8, orig: mov r8, #0).
 * Live: r4=settings, r1=tag, r5=val_ptr, r6=prop_id, r8=ret.
 * Non-match touches only r12 and CPSR, chaining down the 128-way Settings chain.
 */
.global artist_chrono_settings_set_hook
.type artist_chrono_settings_set_hook, %function
artist_chrono_settings_set_hook:
    ldr r12, =0x000061F0
    cmp r6, r12
    bne .Lac_sset_next
    push {r0-r3, r12, lr}
    mov r0, r4
    mov r2, r5
    bl artist_chrono_set
    mov r8, r0
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_000C5EAC
.Lac_sset_next:
#if defined(ARTIST_CHRONO_NEXT_HW_TONE)
    b hw_tone_settings_set_hook
#elif defined(ARTIST_CHRONO_NEXT_JACK_RESUME)
    b jack_resume_settings_set_hook
#elif defined(ARTIST_CHRONO_NEXT_HEADER_BATTERY)
    b header_battery_settings_set_hook
#else
    mov r8, #0
    ldr pc, =FW_A_000C5EAC
#endif
.size artist_chrono_settings_set_hook, .-artist_chrono_settings_set_hook
.ltorg

#ifdef ARTIST_CHRONO_WITH_LETTERS_SCROLL
/* Hook 7: List::on_wheel fast-scroll dispatch (0x0824F0, orig: cmp r5, #0).
 * Live: r4=list, r5=delta. Bypasses A-Z quick scroll on chronological Artist album lists.
 */
.global artist_chrono_wheel_hook
.type artist_chrono_wheel_hook, %function
artist_chrono_wheel_hook:
    mov r0, r4
    bl artist_chrono_should_bypass_letters
    cmp r0, #0
    beq .Lac_wheel_chain
    cmp r5, #0
    ldr pc, =FW_A_000824F4
.Lac_wheel_chain:
    b letters_wheel_hook
.size artist_chrono_wheel_hook, .-artist_chrono_wheel_hook
.ltorg
#endif
