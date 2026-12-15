/* Verified Pixo OS 1.4.1 (iPod Mini 2G / PP5022) firmware addresses.
 * Compatible with both C and GNU ARM assembler (.S). Do not add 'u' suffixes.
 */
#ifndef ENHANCED_141_FW_141_H
#define ENHANCED_141_FW_141_H

#include "../common/fw_addrs.h"

/* Hardware MMIO */
#define FW_PROC_ID              0x60000000
#define FW_USEC_TIMER           0x60005010

/* SDRAM globals */
#define FW_ENGINE_GLOBAL        FW_A_144A8858
#define FW_ENGINE_FILE_INFO     FW_A_144AB694  /* engine_global + 0x2E3C */
#define FW_WIRE_BYTES           FW_A_144B1948
#define FW_TPLY_TIMER_BASE      FW_A_103C9948
#define FW_TMR_WHEEL_MUTEX      FW_A_103CEC30
#define FW_MEDIA_UI_PTR         FW_A_1041E7B4

/* Vtables & static decoder objects */
#define FW_VTABLE_DRV_PRI       FW_A_00022224
#define FW_VTABLE_DRV_SEC       FW_A_000222AC
#define FW_VTABLE_I2S           FW_A_00023A4C
#define FW_VTABLE_AAC           FW_A_0002398C
#define FW_AAC_DECODER_OBJ      FW_A_4000C68C
#define FW_VTABLE_ALAC          FW_A_00024460
#define FW_VTABLE_MEDIA_UI      FW_A_00026318
#define FW_VTABLE_CONVERTER     FW_A_00028CAC

/* IRAM (SRAM) overlay targets & veneers */
#define FW_SRAM_PUMP_START      FW_A_4001B914
#define FW_SRAM_PUBLISH         FW_A_4001B4F0
#define FW_SRAM_PUBLISH_RESUME  FW_A_4001BA80
#define FW_SRAM_MAILBOX         FW_A_4001B4BC
#define FW_SRAM_RESERVE_SLOT    FW_A_4001DA50  /* +0x20 internal shift inside overlay [1] */
#define FW_RING_RELEASE_FN      FW_A_00020C58
#define FW_REGISTRY_LOOKUP      FW_A_00020C20

/* Stock functions & return addresses */
#define FW_MEMCPY               FW_A_000000EC
#define FW_PM_SET_TIMEOUT       FW_A_0004BB8C
#define FW_PM_HOLD_AWAKE        FW_A_0004BC5C
#define FW_HDD_IS_SPINNING      FW_A_0006B470
#define FW_MALLOC               FW_A_000966D4
#define FW_TMR_MUTEX_LOCK       FW_A_0009A21C
#define FW_TMR_MUTEX_UNLOCK     FW_A_0009A85C
#define FW_REQUEST_ALLOC_ERR    FW_A_000A21C4
#define FW_STAGE_RET_1          FW_A_000A2FD0
#define FW_STAGE_RET_2          FW_A_000A2CC4
#define FW_STAGE_RET_3          FW_A_000A22DC
#define FW_STAGE_AFTER_BL       FW_A_000A20FC
#define FW_STAGE_TAIL           FW_A_000D4CB8
#define FW_FILE_APPEND_CALLEE   FW_A_000FDBAC
#define FW_NODE_ALLOC           FW_A_000FB7B0
#define FW_NODE_INIT            FW_A_000E9110
#define FW_TMR_SET_PERIOD       FW_A_000C6DB4
#define FW_TMR_START            FW_A_000CBA30
#define FW_TPLY_ELAPSED_MS      FW_A_000D51C0
#define FW_TPLY_DISPOSE         FW_A_000D5504
#define FW_TPLY_TIMER_FN        FW_A_0011A278
#define FW_TPLY_RELEASE_FN      FW_A_0009642C
#define FW_ITEM_RANK            FW_A_0006EC8C
#define FW_ITEM_AT              FW_A_0006B614
#define FW_ITEM_ELIG            FW_A_000A4D28
#define FW_MONITOR_PLAYING      FW_A_00085344
#define FW_EARLY_WAKE           FW_A_00085498
#define FW_DISPATCH_FILE_FALLBACK FW_A_000D4C68
#define FW_STR_RELEASE          FW_A_000F4ABC
#define FW_DECODER_CMD          FW_A_0010D654
#define FW_DECODER_CMD_READ_RET FW_A_0010D674
#define FW_MIXED_CLOSE          FW_A_0010CE6C
#define FW_IDLE_CLEANUP         FW_A_0010DCE0
#define FW_IDLE_CLEANUP_CONT    FW_A_0010DCE4
#define FW_OUTPTR_CALLER        FW_A_0010CF04
#define FW_OUTPTR_SKIP_RET      FW_A_0010A05C
#define FW_RESET_OUTPTRS_CALLEE FW_A_0013B504
#define FW_OUTPUT_MODE_INIT     FW_A_00109F8C
#define FW_RING_CALLER          FW_A_0010D308
#define FW_RING_INNER           FW_A_00144AEC
#define FW_RING_INNER_RET       FW_A_00144B54
#define FW_RING_OUTER_AFTER_BL  FW_A_00143D0C
#define FW_LIMIT_SLOTS_RESUME   FW_A_00141744
#define FW_RESET_DEC_OUT        FW_A_001207D4
#define FW_RESET_DEC_OUT_CONT   FW_A_001207E0
#define FW_EOF_DRAIN            FW_A_0010DD90
#define FW_EOF_DRAIN_CONT       FW_A_0010DD94
#define FW_QUEUE_EMPTY_CHECK    FW_A_001238D0
#define FW_SELECT_FILE_HOOK_CONT FW_A_0010DCA0
#define FW_SELECT_FILE_HELPER   FW_A_00146048
#define FW_SET_ENGINE_STATE     FW_A_0014575C
#define FW_ENGINE_WAKEUP        FW_A_0013B5C4
#define FW_OUTPUT_STOP          FW_A_0014E8B8
#define FW_OUTPUT_STOP_CONT     FW_A_0014E8BC
#define FW_TXMODE_CONT          FW_A_00129FEC
#define FW_STATECAST_CONT       FW_A_0014DDC4
#define FW_SUBMIT_RESUME        FW_A_0012A4C4
#define FW_ACCOUNT_CALLEE       FW_A_001204F8
#define FW_MP3_PROBE_RET        FW_A_000D3E1C
#define FW_MP3_XING_PROBE       FW_A_00076278
#define FW_MHIT_LOOP_TEST       FW_A_000B0A44

/* Phase 23.6B/23.9 gapless CF-to-SD pre-wake, Queue-5 tail poll & EOF handoff window */
#define GAPLESS_EOF_TIMEOUT_US      900000
#define GAPLESS_PREWAKE_MS          3500
#define GAPLESS_PREWAKE_REARM_MS    8000
#define GAPLESS_PREWAKE_HOLD_MS     6000
#define GAPLESS_FAST_POLL_WINDOW_MS 2200
#define GAPLESS_FAST_POLL_MS        40
#define GAPLESS_IDLE_POLL_MS        500

#endif
