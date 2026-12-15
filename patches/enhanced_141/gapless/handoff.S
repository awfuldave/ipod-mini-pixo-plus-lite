/* 1.4.1 (Mini 2G) OSOS ARM playback handoff FSM.
 * All absolute stock addresses are 1.4.1 image-relative via fw_141.h.
 */
#include "fw_141.h"
#include "ring_geometry.h"
#include "diag.h"

.syntax unified
.arch armv4t
.arm
.text
.p2align 2

.equ GENERATION, 0
.equ PUBLISHED, 4
.equ CLEAN, 8
.equ EXPECTED, 12
.equ OUTPUT, 16
.equ RING, 20
.equ RATE, 24
.equ FORMAT, 28
.equ PHASE, 32                  /* 0 idle, 1 held, 2 parsed, 3 reused, 4 deferred setup, 5 reloading */
.equ ENGINE, 36
.equ LAST_REQUEST, 40
.equ PROSPECT, 44                /* outgoing request cookie; published last by UI */
.equ NEXT_ITEM, 48
.equ NEXT_ID, 52
.equ WAKE_COOKIE, 56             /* nonzero only for the decoder-before-UI case */
.equ DISPATCHING, 60
.equ EOF_TICK, 64
.equ RETIRED_HEAD, 68            /* UI task exclusively owns this linked list */
.equ HARDWARE_TX, 72             /* physical FIFO owned by the outgoing track */
.equ DRIVER, 76                  /* A's primary output adapter */
.equ HANDOFF_SRC, 80             /* outgoing request superseded by the last gapless dispatch */
.equ HANDOFF_SRC_CK, 84          /* its unique 0x2cc cookie (guards allocator address reuse) */
.equ HANDOFF_BYTES, 88

/* BL at 0x0A20F8, in the extended music request constructor. */
.global gapless_stage_successor
.type gapless_stage_successor,%function
gapless_stage_successor:
    DIAG_INC DG_STAGE
    DIAG_TIME DG_T_STAGE
    DIAG_EV 0x05
    push {r0-r3}
    ldr r0, =gapless_handoff_state
    ldr r1, [r0, #GENERATION]
    add r1, r1, #1
    bics r1, r1, #0x80000000
    moveq r1, #1
    str r1, [r0, #GENERATION]
    orr r2, r1, #0x80000000     /* manual play/retry retains a unique cursor */
    ldr r0, [sp, #(0x26c+16)]
    ldr r3, =gapless_fw_base+FW_STAGE_RET_1
    cmp r0, r3
    bne 1f
    ldr r0, [sp, #(0x2a4+16)]
    ldr r3, =gapless_fw_base+FW_STAGE_RET_2
    cmp r0, r3
    bne 1f
    ldr r0, [sp, #(0x2c4+16)]
    ldr r3, =gapless_fw_base+FW_STAGE_RET_3
    cmp r0, r3
    bne 1f
    ldr r0, =gapless_handoff_state
    ldr r3, [r0, #WAKE_COOKIE]
    cmp r3, #0
    beq 3f
    ldr r3, [r0, #EXPECTED]
    cmp r3, r1
    bne 1f
    ldr r3, [r0, #NEXT_ITEM]
    cmp r3, r9
    bne 1f
    ldr r3, [r9, #0x10]
    ldr r0, [r0, #NEXT_ID]
    cmp r3, r0
    bne 1f
3:  mov r2, r1
1:  str r2, [r4, #0x2cc]
#ifdef GAPLESS_DIAG
    push {r0}
    ldr r0, =gapless_diag + 4 * DG_STAGE_CK
    str r2, [r0]
    pop {r0}
#endif
    ldr r0, =gapless_handoff_state
    str r4, [r0, #LAST_REQUEST]
    pop {r0-r3}
    ldr pc, =gapless_fw_base+FW_STAGE_TAIL
.size gapless_stage_successor, . - gapless_stage_successor

/* BL at 0x10D468. Classify clean natural EOF vs forced completion. */
.global gapless_classify_eof
.type gapless_classify_eof,%function
gapless_classify_eof:
    ldr r1, [sp, #0x68]
    ldr r12, =gapless_handoff_state
    mov r2, #0
    cmp r0, #0
    beq 1f
    cmp r1, #0
    bne 1f
    ldrb r3, [r7, #0xc]
    cmp r3, #0
    ldrbeq r3, [r4, #0x994]
    cmpeq r3, #0
    moveq r2, #1
1:  str r2, [r12, #CLEAN]
    bx lr
.size gapless_classify_eof, . - gapless_classify_eof

/* BL at 0x10D4B8. Hold output at clean EOF for validated successor. */
.global gapless_drain_at_eof
.type gapless_drain_at_eof,%function
gapless_drain_at_eof:
    DIAG_INC DG_EOF
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #CLEAN]
    mov r2, #0
    str r2, [r12, #CLEAN]
    str r2, [r12, #PHASE]
    str r2, [r12, #WAKE_COOKIE]
    str r2, [r12, #DISPATCHING]
    cmp r1, #1
    bne 2f
    push {r0-r3, r12, lr}
    bl gapless_trim_eof
    pop {r0-r3, r12, lr}
    ldrb r3, [r4, #0xe54]        /* validated outgoing MP3, AAC-LC and ALAC paths */
    cmp r3, #0
    cmpne r3, #10
    cmpne r3, #11                /* Apple Lossless */
    bne 2f
    ldr r2, =gapless_engine_timing
    ldr r2, [r2, #0x20]          /* outgoing file's selected cookie */
    ldr r1, [r12, #PUBLISHED]
    cmp r1, #0
    beq .Ltry_prospect
    ldr r3, [r12, #GENERATION]
    cmp r1, r3
    bne .Ltry_prospect
    cmp r1, r2
    bne .Lhold
.Ltry_prospect:
    cmp r2, #0
    beq 2f
    ldr r1, [r12, #PROSPECT]
    cmp r1, r2
    bne 2f
    bic r1, r2, #0x80000000
    ldr r3, [r12, #GENERATION]
    cmp r1, r3
    bne 2f
    add r1, r1, #1
    bics r1, r1, #0x80000000
    moveq r1, #1
    str r2, [r12, #WAKE_COOKIE]
.Lhold:
    ldr r2, [r8, #0x940]
    cmp r2, #0
    beq 2f
    ldr r2, [r4, #0xe80]
    cmp r2, #0
    beq 2f
    ldr r3, [r2, #0x60]
    cmp r3, #0
    beq 2f
    push {r0-r3, r12, lr}
    mov r0, r2
    bl gapless_output_tx
    ldr r12, =gapless_handoff_state
    str r0, [r12, #HARDWARE_TX]
    ldr r1, [sp, #8]              /* saved r2 is A's output queue */
    ldr r1, [r1, #0x70]
    str r1, [r12, #DRIVER]
    cmp r0, #0
    pop {r0-r3, r12, lr}
    beq 2f
    str r0, [r12, #ENGINE]
    str r1, [r12, #EXPECTED]
    str r2, [r12, #OUTPUT]
    str r3, [r12, #RING]
    ldr r2, [r12, #WAKE_COOKIE]
    cmp r2, #0
    beq 6f
    push {r0-r3, r12, lr}
    mov r0, r3
    bl .Lhas_pcm
    cmp r0, #0
    pop {r0-r3, r12, lr}
    beq 2f
6:  ldr r1, =FW_USEC_TIMER
    ldr r1, [r1]
    str r1, [r12, #EOF_TICK]
    ldr r1, [r4, #0xe40]
    str r1, [r12, #RATE]
    ldrb r1, [r4, #0xe48]
    ldrb r2, [r4, #0xe49]
    orr r1, r1, r2, lsl #8
    ldrb r2, [r4, #0xe54]
    orr r1, r1, r2, lsl #16
    str r1, [r12, #FORMAT]
    mov r1, #1
    str r1, [r12, #PHASE]
    DIAG_INC DG_HELD
#ifdef GAPLESS_DIAG
    push {r0-r3, r12, lr}
    ldr r0, [r12, #RING]
    ldr r1, [r12, #WAKE_COOKIE]
    bl gapless_diag_eof
    pop {r0-r3, r12, lr}
#endif
    bx lr
2:  mov r1, #0
    str r1, [r12, #WAKE_COOKIE]
    ldr pc, =gapless_fw_base+FW_EOF_DRAIN
.size gapless_drain_at_eof, . - gapless_drain_at_eof

/* BL at 0x10CDD0. Preserve r0/r1 and original CMP result for conditional branch. */
.global gapless_match_decoder
.type gapless_match_decoder,%function
gapless_match_decoder:
    DIAG_INC DG_MATCH
    DIAG_TIME DG_T_MATCH
    DIAG_EV 0x08
    push {r0-r3, r12, lr}
    ldr r12, =gapless_handoff_state
    ldr r2, [r12, #PHASE]
    cmp r2, #1
    cmpne r2, #5
    bne 2f
    TRAIL 0x11
    ldr r0, [r12, #WAKE_COOKIE]
    cmp r0, #0
    beq .Lmatch_buffered
    TRAIL 0x12
    ldr r1, [r12, #DISPATCHING]
    cmp r1, r0
    beq .Lmatch_buffered
    ldr r0, =FW_USEC_TIMER
    ldr r0, [r0]
    ldr r1, [r12, #EOF_TICK]
    sub r0, r0, r1
    ldr r1, =GAPLESS_EOF_TIMEOUT_US
    cmp r0, r1
    bhi 1f
.Lmatch_buffered:
    TRAIL 0x13
    bl gapless_trim_enough_queued
    ldr r12, =gapless_handoff_state
    cmp r0, #0
    beq 1f
3:
    TRAIL 0x15
    ldr r0, [r12, #ENGINE]
    cmp r0, r5
    bne 1f
    TRAIL 0x16
    ldr r0, [r12, #EXPECTED]
    ldr r1, [r12, #GENERATION]
    cmp r1, r0
    ldreq r1, [r12, #PUBLISHED]
    cmpeq r1, r0
    ldreq r1, =gapless_engine_timing
    ldreq r1, [r1, #0x20]
    cmpeq r1, r0
    bne 1f
    TRAIL 0x17
    ldr r0, [r12, #RATE]
    ldr r1, [r4, #0xe40]
    cmp r0, r1
    bne 1f
    TRAIL 0x18
    ldrb r0, [r4, #0xe48]
    ldrb r1, [r4, #0xe49]
    orr r0, r0, r1, lsl #8
    ldr r2, [r12, #FORMAT]
    bic r1, r2, #0xff0000
    cmp r0, r1
    bne 1f
    TRAIL 0x19
    ldrb r1, [r4, #0xe54]
    mov r2, r2, lsr #16
    cmp r2, r1
    bne .Lmixed_source
    TRAIL 0x1a
    ldr r3, [r12, #PHASE]
    cmp r3, #1
    bne 1f
    TRAIL 0x1b
    ldm sp, {r0,r1}
    cmp r0, r1
    bne 1f
    TRAIL 0x1c
.Ldecoder_ready:
    mov r0, #2
    str r0, [r12, #PHASE]
    b 2f
.Lmixed_source:
    TRAIL 0x1d
    cmp r1, #0
    cmpne r1, #10
    bne 1f
    ldr r1, =0x1002              /* validated 16-bit, stereo output */
    cmp r0, r1
    bne 1f
    ldr r0, [r12, #RATE]
    cmp r0, #0
    beq 1f
    ldr r0, [r12, #OUTPUT]
    bl gapless_mixed_dsp_eligible
    cmp r0, #0
    ldr r12, =gapless_handoff_state
    beq 1f
    ldr r3, [r12, #PHASE]
    cmp r3, #5
    beq .Lreopened
    ldm sp, {r0,r1}
    cmn r0, #1
    cmpne r0, r1
    beq 1f
    ldr r1, [r12, #FORMAT]
    mov r1, r1, lsr #16
    add r0, r5, #12
    ldr r3, =gapless_fw_base+FW_REGISTRY_LOOKUP
    mov lr, pc
    bx r3
    ldr r1, [sp, #4]
    cmp r0, r1
    ldr r12, =gapless_handoff_state
    bne 1f
    mov r0, #5
    str r0, [r12, #PHASE]
    pop {r0-r3, r12, lr}
    ldr pc, =gapless_fw_base+FW_MIXED_CLOSE
.Lreopened:
    ldm sp, {r0,r1}
    cmn r0, #1
    beq 1f
    cmp r0, r1
    beq .Ldecoder_ready
1:  ldr r2, [r12, #PHASE]
    cmp r2, #5
    bne .Lreject_decoder
    ldm sp, {r0,r1}
    cmn r0, #1
    beq .Lreject_decoder
    cmp r0, r1
    movne r2, #1
    strne r2, [r12, #PHASE]
.Lreject_decoder:
    SITE 1
    bl .Ldrain
2:  pop {r0-r3, r12, lr}
    cmp r0, r1
    bx lr
.size gapless_match_decoder, . - gapless_match_decoder

/* BL at 0x10CCEC. */
.global gapless_decoder_command
.type gapless_decoder_command,%function
gapless_decoder_command:
    ldr r12, =gapless_handoff_state
    ldr r12, [r12, #PHASE]
    cmp r12, #5
    bne 1f
    push {r0-r3, r12, lr}
    SITE 2
    bl .Ldrain
    pop {r0-r3, r12, lr}
1:  ldr pc, =gapless_fw_base+FW_DECODER_CMD
.size gapless_decoder_command, . - gapless_decoder_command

/* BL at 0x10CD60. */
.global gapless_check_file_result
.type gapless_check_file_result,%function
gapless_check_file_result:
    cmp r0, #0
    bxne lr
    push {r0-r3, r12, lr}
    SITE 3
    bl .Ldrain
    pop {r0-r3, r12, lr}
    cmp r0, #0
    bx lr
.size gapless_check_file_result, . - gapless_check_file_result

/* BL at 0x10CE54. */
.global gapless_cleanup_source
.type gapless_cleanup_source,%function
gapless_cleanup_source:
    push {r0-r3, r12, lr}
    SITE 4
    bl .Ldrain
    pop {r0-r3, r12, lr}
    ldr pc, =gapless_fw_base+FW_IDLE_CLEANUP
.size gapless_cleanup_source, . - gapless_cleanup_source

/* BL at 0x10A024. */
.global gapless_reset_output_pointers
.type gapless_reset_output_pointers,%function
gapless_reset_output_pointers:
    DIAG_INC DG_OUTPTR
    push {r0-r3, r12, lr}
    ldr r12, =gapless_handoff_state
    ldr r0, [r12, #PHASE]
    cmp r0, #0
    beq 3f
    ldr r1, [r12, #OUTPUT]
    cmp r1, r4
    bne 3f
    cmp r0, #2
    bne 2f
    TRAIL 0x21
    ldr r0, [sp, #(24+28)]
    ldr r1, =gapless_fw_base+FW_OUTPTR_CALLER
    cmp r0, r1
    bne 2f
    TRAIL 0x22
    ldr r0, [r12, #EXPECTED]
    ldr r1, [r12, #GENERATION]
    cmp r0, r1
    ldreq r1, [r12, #PUBLISHED]
    cmpeq r0, r1
    bne 2f
    TRAIL 0x23
    ldr r0, [r4, #0x60]
    ldr r1, [r12, #RING]
    cmp r0, r1
    bne 2f
    TRAIL 0x24
    bl .Lcheck_route
    bne 2f
    TRAIL 0x25
    ldrb r1, [r4, #0x69]
    ldrb r2, [r0, #0x25]
    cmp r1, r2
    ldrbeq r1, [r4, #0x68]
    ldrbeq r2, [r0, #0x26]
    cmpeq r1, r2
    bne 2f
    mov r1, #4
    str r1, [r12, #PHASE]
    pop {r0-r3, r12, lr}
    ldr pc, =gapless_fw_base+FW_OUTPTR_SKIP_RET
2:
    SITE 5
    bl .Ldrain
3:  pop {r0-r3, r12, lr}
    ldr pc, =gapless_fw_base+FW_RESET_OUTPTRS_CALLEE
.size gapless_reset_output_pointers, . - gapless_reset_output_pointers

/* BL at 0x143D08. */
.global gapless_configure_ring
.type gapless_configure_ring,%function
gapless_configure_ring:
    DIAG_INC DG_CONFIG
.Lslot_chosen:
    mov r3, r5
    push {r0-r3, r12, lr}
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #PHASE]
    cmp r1, #0
    beq 3f
    ldr r1, [r12, #OUTPUT]
    cmp r1, r4
    bne 3f
    ldr r1, [r12, #PHASE]
    cmp r1, #4
    bne 2f
    TRAIL 0x31
    ldr r1, [sp, #(24+28)]
    ldr r2, =gapless_fw_base+FW_RING_CALLER
    cmp r1, r2
    bne 2f
    TRAIL 0x32
    bl .Lcheck_route
    bne 2f
    TRAIL 0x33
    ldr r1, [r12, #FORMAT]
    ldrb r2, [r4, #0xa0]
    cmp r2, r1, lsr #16
    beq .Lring_format_ready
    mov r0, r4
    bl gapless_mixed_dsp_eligible
    cmp r0, #0
    beq 2f
    ldr r0, [sp]
    ldr r3, [sp, #12]
    ldr r12, =gapless_handoff_state
.Lring_format_ready:
    TRAIL 0x34
    ldr r1, [r12, #EXPECTED]
    ldr r2, [r12, #GENERATION]
    cmp r1, r2
    ldreq r2, [r12, #PUBLISHED]
    cmpeq r1, r2
    bne 2f
    TRAIL 0x35
    ldr r1, [r12, #RING]
    cmp r0, r1
    bne 2f
    TRAIL 0x36
    ldr r1, [r12, #ENGINE]
    add r1, r1, #0x1000
    ldr r1, [r1, #0x940]
    cmp r1, #0
    beq 2f
    TRAIL 0x37
    ldrb r1, [r0, #0x24]
    cmp r1, #3
    ldreq r1, [r0, #0x2c]
    cmpeq r1, r3
    ldrbeq r1, [r0, #0x25]
    ldreq r2, [sp, #4]
    cmpeq r1, r2
    ldrbeq r1, [r0, #0x26]
    ldreq r2, [sp, #8]
    cmpeq r1, r2
    bne 2f
    TRAIL 0x38
    ldr r1, [r0, #0x1c]
    cmp r1, #8
    bls .Lring_capacity_ready
    cmp r1, #GAPLESS_MAX_SLOTS
    bhi 2f
.Lring_capacity_ready:
    TRAIL 0x39
    ldrb r1, [r0, #0x25]
    cmp r1, #0
    bne 2f
    ldr r1, [r0, #0x14]
    ldr r2, [r0, #0x1c]
    cmp r1, r2
    bhs 2f
    TRAIL 0x3a
    ldr r2, [r0, #0x30]
    add r2, r2, r1, lsl #4
    ldr r1, [r12, #ENGINE]
    add r1, r1, #0x1000
    ldr r1, [r1, #0x948]
    ldrb r3, [r2, #8]
    cmp r1, #0
    bne 4f
    cmp r3, #7
    beq 2f
    b 5f
4:  cmp r3, #7
    ldreq r3, [r2]
    cmpeq r3, r1
    bne 2f
    ldr r3, [r2, #0xc]
    tst r3, #0x80000000
    beq 2f
5:  mov r1, #3
    str r1, [r12, #PHASE]
    push {r0-r3, r12, lr}
    bl gapless_trim_reused
    pop {r0-r3, r12, lr}
    DIAG_INC DG_REUSE
    DIAG_EV 0x0a
    pop {r0-r3, r12, lr}
    mov r0, #8
    bx lr
2:
    SITE 6
    bl .Ldrain
3:  pop {r0-r3, r12, lr}
    ldr pc, =gapless_fw_base+FW_RING_INNER
.size gapless_configure_ring, . - gapless_configure_ring

/* BL at 0x10D380. */
.global gapless_reset_decoder_output
.type gapless_reset_decoder_output,%function
gapless_reset_decoder_output:
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #PHASE]
    cmp r1, #3
    ldrne pc, =gapless_fw_base+FW_RESET_DEC_OUT
    mov r1, #0
    add r0, r0, #0x1000
    ldr pc, =gapless_fw_base+FW_RESET_DEC_OUT_CONT
.size gapless_reset_decoder_output, . - gapless_reset_decoder_output

/* BL at 0x10D388. */
.global gapless_clear_running
.type gapless_clear_running,%function
gapless_clear_running:
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #PHASE]
    cmp r1, #3
    strne r0, [r8, #0x940]
    streq r0, [r12, #PHASE]
    streq r0, [r12, #WAKE_COOKIE]
    bx lr
.size gapless_clear_running, . - gapless_clear_running

.Lcheck_route:
    push {r0-r3, r12, lr}
    mov r0, r4
    bl gapless_output_tx
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #HARDWARE_TX]
    cmp r0, r1
    ldreq r0, [r4, #0x70]
    ldreq r1, [r12, #DRIVER]
    cmpeq r0, r1
    pop {r0-r3, r12, pc}

.Lhas_pcm:
    ldr r1, [r0, #0x1c]
    cmp r1, #GAPLESS_MAX_SLOTS
    bhi 2f
    ldr r2, [r0, #0x30]
1:  cmp r1, #0
    beq 2f
    ldrb r3, [r2, #8]
    cmp r3, #5
    cmpne r3, #6
    cmpne r3, #8
    cmpne r3, #9
    moveq r0, #1
    bxeq lr
    add r2, r2, #16
    sub r1, r1, #1
    b 1b
2:  mov r0, #0
    bx lr

/* BHI at 0x14173C. */
.global gapless_limit_primary_slots
.type gapless_limit_primary_slots,%function
gapless_limit_primary_slots:
    ldr r1, [sp, #12]
    ldr r2, =gapless_fw_base+FW_RING_INNER_RET
    cmp r1, r2
    ldreq r1, [sp, #(16+20)]
    ldreq r2, =gapless_fw_base+FW_RING_OUTER_AFTER_BL
    cmpeq r1, r2
    ldreq r1, [sp, #(16+24+28)]
    ldreq r2, =gapless_fw_base+FW_RING_CALLER
    cmpeq r1, r2
    movne r0, #8
    bne 1f
    ldr r1, [sp, #16]
    mov r2, r4
    bl gapless_trim_slot_count
1:
#ifdef GAPLESS_DIAG
    ldr r1, =gapless_diag + 4 * DG_SLOTS
    str r0, [r1]
#endif
    str r0, [r4, #0x1c]
    ldr pc, =gapless_fw_base+FW_LIMIT_SLOTS_RESUME
.size gapless_limit_primary_slots, . - gapless_limit_primary_slots

.Ldrain:
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #PHASE]
    cmp r1, #0
    bxeq lr
    DIAG_INC DG_DRAINED
    DIAG_TIME DG_T_DRAIN
#ifdef GAPLESS_DIAG
    ldr r0, =gapless_diag
    str r1, [r0, #4 * DG_DRAIN_PH]
    ldr r2, [r0, #4 * DG_TRAIL]
    str r2, [r0, #4 * DG_D_TRAIL]
    ldr r2, [r0, #4 * DG_SITE]
    str r2, [r0, #4 * DG_D_SITE]
    ldr r2, [r12, #GENERATION]
    str r2, [r0, #4 * DG_D_GEN]
    ldr r2, [r12, #PUBLISHED]
    str r2, [r0, #4 * DG_D_PUB]
    ldr r2, [r12, #EXPECTED]
    str r2, [r0, #4 * DG_D_EXP]
    ldr r3, =gapless_engine_timing
    ldr r2, [r3, #0x20]
    str r2, [r0, #4 * DG_D_SEL]
    push {r0-r3, r12, lr}
    ldr r0, [r0, #4 * DG_SITE]
    add r0, r0, #0x10
    bl gapless_ev
    pop {r0-r3, r12, lr}
#endif
    mov r0, #0
    str r0, [r12, #PHASE]
    str r0, [r12, #WAKE_COOKIE]
    ldr r0, [r12, #ENGINE]
    cmp r1, #5
    beq .Lcancel_reload
    cmp r1, #4
    ldrne pc, =gapless_trim_drain
    push {r4, lr}
    ldr r4, [r12, #OUTPUT]
    ldr r3, =gapless_trim_drain
    mov lr, pc
    bx r3
    mov r0, r4
    mov r1, #0
    mov r2, #2
    pop {r4, lr}
    ldr pc, =gapless_fw_base+FW_OUTPUT_MODE_INIT
.Lcancel_reload:
    push {r4-r6, lr}
    mov r4, r0
    ldr r5, [r12, #OUTPUT]
    ldr r3, =gapless_fw_base+FW_EOF_DRAIN
    mov lr, pc
    bx r3
    mov r0, r5
    ldr r3, =gapless_fw_base+FW_OUTPUT_STOP
    mov lr, pc
    bx r3
    add r4, r4, #0x1000
    mov r0, #0
    str r0, [r4, #0x940]
    bl gapless_trim_reused
    pop {r4-r6, pc}
.ltorg

/* BL at 0x085330. Runs in application task while r4 is a live request. */
.global gapless_monitor_request
.type gapless_monitor_request,%function
gapless_monitor_request:
    DIAG_INC DG_MONITOR
    push {r0-r3, r7-r11, lr}
    ldr r7, =gapless_handoff_state
    ldr r0, [r7, #LAST_REQUEST]
    cmp r0, r4
    bne .Lmonitor_return
    add r11, r5, #0x2000
    ldr r0, [r11, #0x768]
    cmp r0, #1
    ldrbeq r0, [r11, #0x9b0]
    cmpeq r0, #0
    ldrbeq r0, [r11, #0x9d5]
    cmpeq r0, #0
    bne .Lmonitor_invalidate
    ldrb r0, [r4, #0x2b9]
    cmp r0, #0
    bne .Lmonitor_invalidate
    ldrb r0, [r4, #0x2b6]
    cmp r0, #1
    bne .Lmonitor_invalidate
    ldr r0, [r4, #0x24]
    ldr r1, =0x46494c45
    cmp r0, r1
    ldrne r1, =0x4d46494c
    cmpne r0, r1
    bne .Lmonitor_invalidate
    ldr r8, [r4, #0x2cc]
    cmp r8, #0
    beq .Lmonitor_invalidate
    ldr r0, =gapless_engine_timing
    ldr r0, [r0, #0x20]
    cmp r0, r8
    bne .Lmonitor_invalidate
    ldr r0, [r7, #GENERATION]
    bic r1, r8, #0x80000000
    cmp r0, r1
    bne .Lmonitor_invalidate
    ldrb r0, [r5, #0x233]
    cmp r0, #0
    bne .Lmonitor_invalidate
    ldr r9, [r5, #0x2a4]
    ldr r10, [r5, #0x2a8]
    cmp r9, #0
    cmpne r10, #0
    beq .Lmonitor_invalidate
    ldr r0, [r9, #4]
    ldr r1, =0x706c7374
    cmp r0, r1
    bne .Lmonitor_invalidate
    ldr r0, [r10]
    cmp r0, r9
    bne .Lmonitor_invalidate
    ldrh r0, [r9, #0xdc]
    cmp r0, #0                  /* Repeat Off=0 and Repeat All=1 have successors. */
    beq .Lmonitor_repeat_ok
    cmp r0, #1                  /* Repeat One=2 remains a stock-drain transition. */
    bne .Lmonitor_invalidate
.Lmonitor_repeat_ok:
    ldrb r0, [r9, #0xe4]
    tst r0, #1
    ldrbeq r0, [r9, #0xe5]
    tsteq r0, #2
    bne .Lmonitor_invalidate
    ldr r0, [r9, #0x24]
    cmp r0, #0
    beq .Lmonitor_invalidate
    ldrh r11, [r0, #0x2e]
    cmp r11, #2
    blo .Lmonitor_invalidate
    mov r0, r10
    mov r1, #39
    mov r2, #0
    ldr r3, =gapless_fw_base+FW_ITEM_RANK
    mov lr, pc
    bx r3
    cmp r0, #0
    blt .Lmonitor_invalidate
    add r3, r0, #1
    cmp r3, r11
    blo .Lmonitor_have_next_index
    cmp r11, #2             /* Empty or 1-track queue: self-repeat uses stock drain. */
    blo .Lmonitor_invalidate
    ldrb r0, [r9, #0xe4]
    tst r0, #5              /* Bit 0: Shuffle reshuffles at wrap (0x0C996C); Bit 2: 0x6DDB8 no-wrap. */
    bne .Lmonitor_invalidate
    ldrh r0, [r9, #0xdc]
    cmp r0, #1              /* Repeat All wraps the final item to row zero. */
    bne .Lmonitor_invalidate
    mov r3, #0
.Lmonitor_have_next_index:
    mov r0, r9
    mov r1, #39
    mov r2, #0
    ldr r12, =gapless_fw_base+FW_ITEM_AT
    mov lr, pc
    bx r12
    cmp r0, #0
    beq .Lmonitor_invalidate
    cmp r0, r10
    beq .Lmonitor_invalidate
    ldr r1, [r0, #0x20]
    cmp r1, #0
    beq .Lmonitor_invalidate
    ldr r2, [r1, #0xc]
    ldr r3, =0x46494c45
    cmp r2, r3
    bne .Lmonitor_invalidate
    mov r11, r0
    ldr r3, =gapless_fw_base+FW_ITEM_ELIG
    mov lr, pc
    bx r3
    cmp r0, #0
    beq .Lmonitor_invalidate
    mov r0, r11
    ldr r1, [r0, #0x10]
    cmp r1, #0
    beq .Lmonitor_invalidate
    ldr r2, [r7, #WAKE_COOKIE]
    cmp r2, r8
    bne .Lmonitor_publish
    push {r0-r3, r12, lr}
    bl gapless_restore_monitor_period
    pop {r0-r3, r12, lr}
    ldr r2, [r7, #NEXT_ITEM]
    cmp r2, r0
    ldreq r2, [r7, #NEXT_ID]
    cmpeq r2, r1
    bne .Lmonitor_invalidate
    ldr r2, [r7, #PHASE]
    cmp r2, #1
    bne .Lmonitor_return
    ldr r2, =FW_USEC_TIMER
    ldr r2, [r2]
    ldr r3, [r7, #EOF_TICK]
    sub r2, r2, r3
    ldr r3, =GAPLESS_EOF_TIMEOUT_US
    cmp r2, r3
    bhi .Lmonitor_invalidate
    ldr r2, [r7, #DISPATCHING]
    cmp r2, #0
    bne .Lmonitor_return
    str r8, [r7, #DISPATCHING]
    str r4, [r7, #HANDOFF_SRC]
    str r8, [r7, #HANDOFF_SRC_CK]
    pop {r0-r3, r7-r11, lr}
    ldr pc, =gapless_fw_base+FW_EARLY_WAKE
.Lmonitor_publish:
    str r0, [r7, #NEXT_ITEM]
    str r1, [r7, #NEXT_ID]
    str r8, [r7, #PROSPECT]
    push {r0-r3, r12, lr}
    mov r0, r5
    mov r1, r4
    mov r2, r8
    bl gapless_maybe_prewake
    pop {r0-r3, r12, lr}
    b .Lmonitor_return
.Lmonitor_invalidate:
    mov r0, #0
    str r0, [r7, #PROSPECT]
    str r0, [r7, #NEXT_ITEM]
    push {r0-r3, r12, lr}
    bl gapless_restore_monitor_period
    pop {r0-r3, r12, lr}
.Lmonitor_return:
    /* Fix B2: mask stale [0x1039030C]==2 (ENGINE_STOPPED) while gapless handoff
     * is actively in-flight for this playing request within GAPLESS_EOF_TIMEOUT_US.
     */
    ldr r0, [r7, #LAST_REQUEST]
    cmp r0, r4
    bne .Lmonitor_stock
    ldr r0, [r7, #PHASE]
    cmp r0, #0
    beq .Lmonitor_stock
    ldr r0, [r4, #0x2cc]
    cmp r0, #0
    beq .Lmonitor_stock
    ldr r1, [r7, #PUBLISHED]
    cmp r0, r1
    bne .Lmonitor_stock
    ldrb r0, [r4, #0x2b6]
    cmp r0, #1
    bne .Lmonitor_stock
    add r1, r5, #0x2000
    ldr r0, [r1, #0x768]
    cmp r0, #1
    bne .Lmonitor_stock
    ldr r0, =FW_USEC_TIMER
    ldr r0, [r0]
    ldr r1, [r7, #EOF_TICK]
    sub r0, r0, r1
    ldr r1, =GAPLESS_EOF_TIMEOUT_US
    cmp r0, r1
    bhs .Lmonitor_stock
    pop {r0-r3, r7-r11, lr}
    mov r0, #1
    mov r8, #1
    add r7, r5, #0x2000
    ldr pc, =gapless_fw_base+FW_MONITOR_PLAYING
.Lmonitor_stock:
    pop {r0-r3, r7-r11, lr}
    mov r0, r6
    bx lr
.size gapless_monitor_request, . - gapless_monitor_request

/* Stale-request guard for the stock advance sites 0x08549C / 0x0854DC.
 * In: r4 = monitored request. Out: r0 = 1 iff r4 is the exact outgoing request
 * (address + unique 0x2cc cookie) already superseded by a gapless dispatch, and a
 * newer request is live (LAST_REQUEST != 0 && LAST_REQUEST != r4). Cold boot,
 * the live successor and any freshly constructed request always return 0.
 * Clobbers r0-r3 only.
 */
.global gapless_advance_is_stale
.type gapless_advance_is_stale,%function
gapless_advance_is_stale:
    ldr r3, =gapless_handoff_state
    mov r0, #0
    ldr r1, [r3, #LAST_REQUEST]
    cmp r1, #0
    cmpne r1, r4
    bxeq lr
    ldr r1, [r3, #HANDOFF_SRC]
    cmp r1, r4
    bxne lr
    ldr r1, [r3, #HANDOFF_SRC_CK]
    cmp r1, #0
    bxeq lr
    ldr r2, [r4, #0x2cc]
    cmp r1, r2
    moveq r0, #1
    bx lr
.ltorg
.size gapless_advance_is_stale, . - gapless_advance_is_stale

#if !defined(GAPLESS_WITH_SLEEP_EOT)
/* BL at 0x08549C (orig bl 0x0A2220): near-end advance, standalone gapless. */
.global gapless_early_advance_guard
.type gapless_early_advance_guard,%function
gapless_early_advance_guard:
    push {r0, lr}
    bl gapless_advance_is_stale
    cmp r0, #0
    pop {r0, lr}
    bxne lr
    ldr pc, =FW_A_000A2220
.ltorg
.size gapless_early_advance_guard, . - gapless_early_advance_guard

/* BL at 0x0854DC (orig bl 0x0A2220): drained/EOF advance, standalone gapless. */
.global gapless_eof_advance_guard
.type gapless_eof_advance_guard,%function
gapless_eof_advance_guard:
    push {r0, lr}
    bl gapless_advance_is_stale
    cmp r0, #0
    pop {r0, lr}
    bxne lr
    ldr pc, =FW_A_000A2220
.ltorg
.size gapless_eof_advance_guard, . - gapless_eof_advance_guard
#endif

/* BLNE at 0x0A22BC. */
.global gapless_defer_old_request
.type gapless_defer_old_request,%function
gapless_defer_old_request:
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #LAST_REQUEST]
    cmp r1, r0
    bne 1f
    ldr r1, [r12, #DISPATCHING]
    cmp r1, #0
    beq 1f
    ldr r2, [r0, #0x2cc]
    cmp r1, r2
    moveq r0, #1
    beq 2f
1:  ldrb r0, [r0, #0x2b8]
2:  cmp r12, #0
    bx lr
.ltorg
.size gapless_defer_old_request, . - gapless_defer_old_request

/* BL at 0x0A41DC. */
.global gapless_retire_request
.type gapless_retire_request,%function
gapless_retire_request:
    strb r8, [r6, #0x2b6]
    ldr r12, =gapless_handoff_state
    ldr r1, [r12, #LAST_REQUEST]
    cmp r1, r6
    bxne lr
    ldr r1, [r12, #DISPATCHING]
    cmp r1, #0
    bxeq lr
    ldr r2, [r6, #0x2cc]
    cmp r1, r2
    bxne lr
    ldr r1, [r12, #RETIRED_HEAD]
    str r1, [r6, #0x2bc]
    str r6, [r12, #RETIRED_HEAD]
    bx lr
.size gapless_retire_request, . - gapless_retire_request

/* BL at 0x0A21F8. */
.global gapless_dispose_request
.type gapless_dispose_request,%function
gapless_dispose_request:
    ldr r12, =gapless_handoff_state+RETIRED_HEAD
1:  ldr r1, [r12]
    cmp r1, #0
    beq .Ldispose_unclaimed
    cmp r1, r4
    addne r12, r1, #0x2bc
    bne 1b
    ldr r1, [r4, #0x2bc]
    str r1, [r12]
    mov r1, #600
    ldr pc, =gapless_fw_base+FW_TPLY_RELEASE_FN
.Ldispose_unclaimed:
    push {r0, lr}
    mov r1, r4
    bl gapless_trim_dispose
    cmp r0, #0
    pop {r0, lr}
    ldreq pc, =gapless_fw_base+FW_TPLY_DISPOSE
    mov r0, #0
    bx lr
.ltorg
.size gapless_dispose_request, . - gapless_dispose_request

.bss
.p2align 2
.global gapless_handoff_state
.type gapless_handoff_state,%object
gapless_handoff_state:
    .space HANDOFF_BYTES
.size gapless_handoff_state, .-gapless_handoff_state
