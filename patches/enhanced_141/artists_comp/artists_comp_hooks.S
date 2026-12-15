#include "../common/fw_addrs.h"
.syntax unified
.arch armv4t
.arm
.text
.balign 4

/* 1.4.1 Artist index builder @ 0x048E38 (displaced: add r2, sp, #8).
 * Live: r5 = query ([r5] = prefs), r6 = item ([r6, #0x20] = track).
 * Exclude compilation tracks (track + 0x11 & 2) only when index mask == 4 and
 * Settings -> Compilations is On (prefs[0xB39] bit 0 clear).
 */
.global artists_filter_hook
.type artists_filter_hook, %function
artists_filter_hook:
    ldr r0, [sp, #0x218]
    cmp r0, #4
    bne .Lartists_resume
    ldr r0, [r5]
    cmp r0, #0
    beq .Lartists_filter
    add r0, r0, #0xB00
    ldrb r0, [r0, #0x39]
    tst r0, #1
    bne .Lartists_resume
.Lartists_filter:
    ldr r0, [r6, #0x20]
    ldrb r0, [r0, #0x11]
    tst r0, #2
    ldrne pc, =FW_A_00048F44
.Lartists_resume:
    add r2, sp, #8
    ldr pc, =FW_A_00048E3C
.ltorg
.size artists_filter_hook, .-artists_filter_hook

/* 1.4.1 Artists All-row zero-artist guard @ 0x0BEB30 (entered when Z == 1).
 * Allow row 0 (All) when [query + 0xA8C] artist index cache is non-null.
 */
.global artists_all_guard
.type artists_all_guard, %function
artists_all_guard:
    cmp r6, #0
    ldrne pc, =FW_A_000BEB6C
    ldr r0, [r5, #0x1c]
    ldr r0, [r0, #0xa8c]
    cmp r0, #0
    ldreq pc, =FW_A_000BEB6C
    ldr pc, =FW_A_000BEB34
.ltorg
.size artists_all_guard, .-artists_all_guard

/* Query::item_matches artist-filter compare @ 0x04C6A8 (orig: bl 0x00040CDC).
 * Live: r1/r2 = track artist ptr/len, r3 = filter text (query + 0x272),
 * [sp] = filter length, r4 = item ([r4, #0x20] = track). Returns 0 on match.
 * The Compilations sentinel filter (length 1, char 0xFFFF) matches tracks whose
 * compilation flag (track + 0x11 & 2) is set; anything else is the stock compare.
 */
.global compilations_artist_match_hook
.type compilations_artist_match_hook, %function
compilations_artist_match_hook:
    ldr r12, [sp]
    cmp r12, #1
    ldrne pc, =FW_A_00040CDC
    ldrh r12, [r3]
    add r12, r12, #1
    cmp r12, #0x10000
    ldrne pc, =FW_A_00040CDC
    ldr r0, [r4, #0x20]
    ldrb r0, [r0, #0x11]
    tst r0, #2
    movne r0, #0
    moveq r0, #1
    mov pc, lr
.ltorg
.size compilations_artist_match_hook, .-compilations_artist_match_hook

/* Playlists list row count (0x0C8364, orig: bl 0x06E68C = playlist count incl. master).
 * On-The-Go is always the last playlist; with Settings -> On-The-Go Off (prefs[0xB39] bit 2)
 * report one fewer so its row is not listed. Live: r0 = query; r1, r12 are free here.
 */
.global compilations_playlist_count_hook
.type compilations_playlist_count_hook, %function
compilations_playlist_count_hook:
    ldr r12, [r0]
    add r1, r0, #0xA00
    ldr r0, [r1, #0x80]
    cmp r12, #0
    moveq pc, lr
    add r12, r12, #0xB00
    ldrb r12, [r12, #0x39]
    tst r12, #4
    moveq pc, lr
    cmp r0, #2
    subcs r0, r0, #1
    mov pc, lr
.size compilations_playlist_count_hook, .-compilations_playlist_count_hook

/* Settings::get_property default exit (0x070A30, orig: mov r0, #0), chain tail.
 * Live: r5=settings, r1=tag, r2=prop_id. Non-match touches only r0, r12 and CPSR.
 */
.global compilations_settings_get_hook
.type compilations_settings_get_hook, %function
compilations_settings_get_hook:
    push {r0-r3, lr}
    mov r0, r5
    mov r1, r2
    bl compilations_get
    movs r12, r0
    pop {r0-r3, lr}
    bmi .Lcomp_sget_next
    ldr r11, =0x000027A1             /* On; Off is the next string id */
    addeq r11, r11, #1
    ldr r12, =0x70724944
    cmp r1, r12
    ldreq pc, =FW_A_00070440
    ldr r12, =0x53747220
    cmp r1, r12
    ldreq pc, =FW_A_000709DC
    ldr pc, =FW_A_00070A28
.Lcomp_sget_next:
    mov r0, #0
    ldr pc, =FW_A_00070A34
.size compilations_settings_get_hook, .-compilations_settings_get_hook
.ltorg

/* Settings::set_property default exit (0x0C5EA8, orig: mov r8, #0), chain tail.
 * Live: r4=settings, r1=tag, r5=val_ptr, r6=prop_id, r8=ret.
 */
.global compilations_settings_set_hook
.type compilations_settings_set_hook, %function
compilations_settings_set_hook:
    ldr r12, =0x000061C3             /* our props: 0x61C3..0x61D9 (compilations_set sorts them out) */
    sub r12, r6, r12
    cmp r12, #0x16
    bhi .Lcomp_sset_next
    push {r0-r3, r12, lr}
    mov r0, r4
    mov r2, r5
    mov r3, r6
    bl compilations_set
    mov r8, r0
    pop {r0-r3, r12, lr}
    ldr pc, =FW_A_000C5EAC
.Lcomp_sset_next:
    mov r8, #0
    ldr pc, =FW_A_000C5EAC
.size compilations_settings_set_hook, .-compilations_settings_set_hook
.ltorg
