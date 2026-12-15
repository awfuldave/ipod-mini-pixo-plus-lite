/* Pixo OS 1.4.1 (Mini 2G) file-node and decoder-selection hooks.
 * All stock addresses come from fw_141.h. Linker supplies gapless_handoff_state.
 */
#include "fw_141.h"
#include "diag.h"

.syntax unified
.arch armv4t
.arm
.text
.balign 4

.global gapless_store_request_timing
.type gapless_store_request_timing,%function
gapless_store_request_timing:
    stm     r12, {r0-r3}            /* displaced request snapshot */
    mov     r0, #0
    str     r0, [r12, #16]          /* generation before request submit */
    bx      lr
.size gapless_store_request_timing, . - gapless_store_request_timing

.global gapless_file_append
.type gapless_file_append,%function
gapless_file_append:
    /* 0x0D4B74 frame is 344 bytes. 0x0D4CB8 saved its creator's LR at SP+52.
     * Require the expanded music constructor (0x0A20FC) before taking a pointer
     * past the legacy 'tply', including on indirect callers.
     */
    ldr     ip, [sp, #396]
    ldr     r3, =FW_STAGE_AFTER_BL
    cmp     ip, r3
    addeq   r3, r5, #0x2a8
    movne   r3, #0
    mov     ip, r3
    mov     r3, #0                  /* stock FILE flag */
.Lappend_node:
    push    {ip, lr}                /* private fifth argument */
    ldr     ip, =FW_FILE_APPEND_CALLEE
    mov     lr, pc
    bx      ip
.Lappend_return:
    pop     {ip, pc}
.size gapless_file_append, . - gapless_file_append

.global gapless_cached_file_append
.type gapless_cached_file_append,%function
gapless_cached_file_append:
    /* At 0x0D4C54 r4 is the source record and r5 the tply.
     * 0x0D4CB8 saved r5/r7 are SP+24/32 -> +368/+376 inside 344B frame (+12 for push {r0-r2}).
     */
    push    {r0-r2}
    ldr     r0, [sp, #(396+12)]
    ldr     r1, =FW_STAGE_AFTER_BL
    cmp     r0, r1
    bne     .Luntimed_cache
    ldr     r0, [sp, #(368+12)]
    ldr     r1, [r0, #0xc]
    ldr     r2, =0x46494c45         /* database FILE, effective MFIL */
    cmp     r1, r2
    bne     .Luntimed_cache
    ldr     r2, [sp, #(376+12)]
    add     r2, r2, #0x2000
    ldr     r2, [r2, #0x9d0]
    ldr     r1, [r4, #0x110]        /* stock already uses this live object */
    cmp     r1, #0
    beq     .Luntimed_cache
    cmp     r1, r2
    bne     .Luntimed_cache
    ldr     r2, [r1, #4]
    ldr     ip, =0x74726368         /* 'trch' */
    cmp     r2, ip
    ldreq   r0, [r0, #0x14]
    ldreq   r2, [r1, #0x18]
    cmpeq   r0, r2
    bne     .Luntimed_cache
    /* Fix B1: if trch is unpopulated (fresh flush=1 miss during handoff) and
     * [r4+4] FAT32 path is intact, release temporary [sp] ':0x...' string and
     * fall back to stock 'FILE' dispatch -> gapless_file_append.
     */
    ldrb    r2, [r1, #0x148]        /* trch->complete */
    cmp     r2, #0
    bne     .Ltrch_ready
    ldr     r2, [r1, #0x20]         /* span0 */
    cmp     r2, #0
    ldrne   r2, [r2, #0x10]         /* span0->filled */
    cmpne   r2, #0
    bne     .Ltrch_ready
    ldrb    r2, [r4, #4]            /* verify [r4+4] path non-empty */
    cmp     r2, #0
    beq     .Ltrch_ready
    pop     {r0-r2}                 /* restore exact 0x0D4B74 sp (NO add sp, #4!) */
    mov     r0, sp
    mov     r1, #0
    ldr     ip, =FW_STR_RELEASE
    mov     lr, pc
    bx      ip
    ldr     pc, =FW_DISPATCH_FILE_FALLBACK
.Ltrch_ready:
    add     ip, r5, #0x2a8
    b       .Lcache_append
.Luntimed_cache:
    mov     ip, #0
.Lcache_append:
    pop     {r0-r2}
    b       .Lappend_node           /* r3=1, native MFIL notification */
.size gapless_cached_file_append, . - gapless_cached_file_append

.global gapless_make_file_node
.type gapless_make_file_node,%function
gapless_make_file_node:
    /* 0x0FBB44 (104B), 0x0FDBE8 (24B) and 0x0FDBAC (16B) sum to 144 bytes.
     * Saved caller LR at SP+140 authenticates optional 5th argument at SP+144.
     */
    ldr     ip, [sp, #140]
    adr     r1, .Lappend_return
    cmp     ip, r1
    ldreq   r3, [sp, #144]
    movne   r3, #0
    push    {r3, r4, r5, lr}
    mov     r0, #84                 /* stock file node (64) plus 5 words */
    ldr     ip, =FW_NODE_ALLOC
    mov     lr, pc
    bx      ip
    cmp     r0, #0
    beq     .Lnode_return
    ldr     ip, =FW_NODE_INIT       /* original initializer on allocated node */
    mov     lr, pc
    bx      ip
    ldr     r3, [sp]
    cmp     r3, #0
    adr     ip, .Lempty_timing
    movne   ip, r3
    ldm     ip, {r1-r5}
    add     ip, r0, #64
    stm     ip, {r1-r5}
.Lnode_return:
    pop     {r3, r4, r5, pc}
.size gapless_make_file_node, . - gapless_make_file_node

.global gapless_note_append
.type gapless_note_append,%function
gapless_note_append:
    /* Both successful list insertion paths join at 0x0FBC0C under list lock. */
    DIAG_TIME DG_T_NOTE
    DIAG_EV 0x06
    ldr     r1, [r4, #80]
    cmp     r1, #0
    ldrne   ip, =gapless_handoff_state
    strne   r1, [ip, #4]
#ifdef GAPLESS_DIAG
    ldr     ip, =gapless_diag + 4 * DG_NOTE_CK
    str     r1, [ip]
#endif
    mov     r0, #1                  /* displaced instruction */
    bx      lr
.size gapless_note_append, . - gapless_note_append

.global gapless_bind_selection
.type gapless_bind_selection,%function
gapless_bind_selection:
    /* r7 = destination, r6 = selected list node. Bind only the decoder's
     * destination at engine 0x144A8858 + 0x2E3C = 0x144AB694.
     */
    ldr     ip, =FW_ENGINE_FILE_INFO
    cmp     r7, ip
    bne     .Lcopy_info
    ldrsb   ip, [r6, #24]
    cmp     ip, #0
    blt     .Lcopy_info
    push    {r0-r5, r12, lr}
    DIAG_INC DG_BIND
    DIAG_TIME DG_T_BIND
    DIAG_EV 0x07
    ldr     ip, =gapless_engine_timing
    ldr     r4, [r6, #80]
    cmp     r4, #0
    beq     .Lbind                  /* untagged selects always expire cursor */
    ldr     r5, [ip, #32]
    cmp     r4, r5
    beq     .Lbound                 /* same valid cookie may be a codec retry */
.Lbind:
    mov     r5, #0
    str     r5, [ip, #28]           /* cursor disabled until decoder origin */
    str     r5, [ip, #16]
    str     r5, [ip, #20]
    str     r5, [ip, #24]
    add     r5, r6, #64
    ldm     r5, {r0-r3}
    stm     ip, {r0-r3}
    str     r4, [ip, #32]
.Lbound:
    pop     {r0-r5, r12, lr}
.Lcopy_info:
    ldr     ip, =FW_MEMCPY          /* tail-call displaced 48-byte memcpy */
    bx      ip
.balign 4
.Lempty_timing:
    .word   0, 0, 0, 0, 0
.ltorg
.size gapless_bind_selection, . - gapless_bind_selection

.section .bss.gapless_engine_timing,"aw",%nobits
.balign 4
.global gapless_engine_timing
.type gapless_engine_timing,%object
gapless_engine_timing:
    .space 36                       /* timing, cursor, selected request cookie */
.size gapless_engine_timing, . - gapless_engine_timing
