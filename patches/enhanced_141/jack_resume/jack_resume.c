/* Smart Headphone-Jack Auto-Resume, Asymmetric Debounce & Missed-Edge Self-Healing
 * for iPod Mini 2G 1.4.1 (prefs[0xB3F]).
 *   prefs[0xB3F] == 0: Pause  (stock default: pause on unplug, manual resume)
 *   prefs[0xB3F] == 1: Resume (pause on unplug + one-shot auto-resume on plug-in)
 *   prefs[0xB3F] == 2: Off    (ignore jack unplug for worn 3.5mm jacks)
 *
 * 4B .bss (g_jack_paused partitioned into 4 independent single-byte lanes):
 *   [+0] JP_PAUSED   - MediaUI: 0|1 one-shot unplug-pause provenance
 *   [+1] JP_DEBOUNCE - GPIO monitor thread: 0|1 active debounce window guard
 *   [+2] JP_PENDING  - Monitor sets 0x80|(0|1); MediaUI clears to 0 on ack/heal
 *   [+3] JP_TICKS    - MediaUI only: [1:0]=hw_ticks, [3:2]=ui_ticks, [4]=ui_pol
 * 0B .data, 0B .rodata.
 */
#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define BYTE(p, o) (*(volatile u8 *)((u8 *)(p) + (o)))
#define WORD(p, o) (*(volatile u32 *)((u8 *)(p) + (o)))
#define CALL(a, t) ((t)(a))

#define JR_UNPLUG_DEBOUNCE_MS 60u
#define JR_PLUGIN_DEBOUNCE_MS 280u
#define JR_RECONCILE_TICKS    2u

#define FW_HP_OBJ_SLOT   FW_A_10419760
#define FW_HP_CACHED_VAL FW_A_10419764
#define FW_SENSOR_STATE  FW_A_1041F1BC

volatile u32 g_jack_paused;

#define JP_LANE(off) (*(volatile u8 *)((volatile u8 *)&g_jack_paused + (off)))
#define JP_PAUSED    JP_LANE(0u)
#define JP_DEBOUNCE  JP_LANE(1u)
#define JP_PENDING   JP_LANE(2u)
#define JP_TICKS     JP_LANE(3u)

static u32 jr_get_mode(u8 *ui) {
    u8 *query, *prefs;
    u32 mode;
    if (!ui || !(query = (u8 *)WORD(ui, 0x1Cu)) ||
        !(prefs = (u8 *)WORD(query, 0x00u)))
        return 0u;
    mode = prefs[0xB3Fu];
    return (mode < 3u) ? mode : 0u;
}

static u32 jr_read_live_hp(void) {
    u8 *obj = (u8 *)WORD(FW_HP_OBJ_SLOT, 0u);
    if (obj)
        return CALL(FW_A_0008D350, u32 (*)(u8 *))(obj + 4u) ? 1u : 0u;
    return CALL(FW_A_000D24F4, u32 (*)(void))() ? 1u : 0u;
}

/* Mandatory Safeguard 1: Unconditionally re-arm GPIOA_INT_LEV[7] & GPIOA_INT_EN[7]
 * whenever hp_obj != NULL (never gate on BYTE(obj, 6u) != cand).
 */
static void jr_sync_gpio_obj(u32 cand) {
    u8 *obj = (u8 *)WORD(FW_HP_OBJ_SLOT, 0u);
    u32 norm = cand ? 1u : 0u;
    if (!obj)
        return;
    BYTE(obj, 6u) = (u8)norm;
    CALL(FW_A_000C40BC, void (*)(u8 *, u32))(obj + 4u, norm ? 0u : 1u);
    CALL(FW_A_000C4084, void (*)(u8 *, u32))(obj + 4u, 1u);
}

/* Mandatory Safeguard 2: Single exit path guarantees jr_sync_gpio_obj(cand)
 * and JP_DEBOUNCE = 0u execute on immediate sleep bypass, mid-loop sleep, and
 * normal post-timeout verification.
 */
u32 jack_resume_debounce(void) {
    u32 cand;

    for (;;) {
        u32 wait_ms, rc, after;

        cand = jr_read_live_hp();
        if (CALL(FW_A_00106860, u32 (*)(void))() != 0u)
            break;
        JP_DEBOUNCE = 1u;
        wait_ms = cand ? JR_PLUGIN_DEBOUNCE_MS : JR_UNPLUG_DEBOUNCE_MS;
        rc = CALL(FW_A_00091C00, u32 (*)(u32, u32))(0x87u, wait_ms);
        if (rc != 5u) {
            CALL(FW_A_00091A18, void (*)(u32))(0x99u);
            continue;
        }
        after = jr_read_live_hp();
        if (after == cand)
            break;
    }
    jr_sync_gpio_obj(cand);
    JP_DEBOUNCE = 0u;
    return cand;
}

void jack_resume_post_sensor(u32 hp) {
    u32 norm = hp ? 1u : 0u;
    if (WORD(FW_SENSOR_STATE, 12u) != 0u) {
        BYTE(FW_SENSOR_STATE, 1u) = (u8)(norm ^ 1u);
    }
    JP_PENDING = (u8)(0x80u | norm);
    CALL(FW_A_00099C64, void (*)(u32))(12u);
}

void jack_resume_on_jack(u8 *ui, u32 inserted) {
    u32 norm = inserted ? 1u : 0u;
    u32 mode = jr_get_mode(ui);

    if ((JP_PENDING & 0x81u) == (0x80u | norm)) {
        JP_PENDING = 0u;
    }
    JP_TICKS = (u8)(JP_TICKS & 0x03u);

    if (norm != 0u) {
        u32 should_resume = (mode == 1u && JP_PAUSED != 0u) ? 1u : 0u;
        JP_PAUSED = 0u;
        CALL(FW_A_000C1300, void (*)(u32))(0x33000012u);
        CALL(FW_A_00094A28, void (*)(u32))(1u);
        CALL(FW_A_0005D010, void (*)(void))();
        if (should_resume && ui &&
            CALL(FW_A_0008DC64, u32 (*)(u8 *))(ui) != 0u) {
            CALL(FW_A_000D2488, void (*)(u8 *))(ui);
        }
        return;
    }

    /* Headphone unplugged (norm == 0). */
    if (mode == 2u) {
        JP_PAUSED = 0u;
    } else if ((CALL(FW_A_001056F4, u32 (*)(void))() >> 16) != 4u) {
        if (ui && CALL(FW_A_0008DC80, u32 (*)(u8 *))(ui) != 0u) {
            if (BYTE(ui, 0x190Au) != 0u) {
                CALL(FW_A_0002DDB8, void (*)(u8 *))(ui);
            }
            CALL(FW_A_000D2488, void (*)(u8 *))(ui);
            if (mode == 1u && CALL(FW_A_0008DC64, u32 (*)(u8 *))(ui) != 0u) {
                JP_PAUSED = 1u;
            }
        }
    }
    CALL(FW_A_000C1300, void (*)(u32))(0x33000013u);
}

void jack_resume_reconcile(u8 *ui) {
    u8 *obj;
    u32 live_hp, cached_hp;
    u8 ticks, pend;

    CALL(FW_A_0003EAA4, void (*)(u8 *))(ui);

    if (CALL(FW_A_00106860, u32 (*)(void))() != 0u || JP_DEBOUNCE != 0u) {
        JP_TICKS = 0u;
        return;
    }

    cached_hp = WORD(FW_HP_CACHED_VAL, 0u) ? 1u : 0u;
    obj = (u8 *)WORD(FW_HP_OBJ_SLOT, 0u);
    ticks = JP_TICKS;

    /* Path A (guarded on hp_obj != NULL so tests without hp_obj never touch MMIO):
     * Heal persistent live-vs-cached mismatch by re-arming GPIO & kicking 0x87.
     */
    if (obj) {
        live_hp = CALL(FW_A_0008D350, u32 (*)(u8 *))(obj + 4u) ? 1u : 0u;
        if (live_hp != cached_hp) {
            u32 hw_cnt = (u32)(ticks & 0x03u) + 1u;
            if (hw_cnt >= JR_RECONCILE_TICKS) {
                JP_TICKS = 0u;
                jr_sync_gpio_obj(live_hp);
                CALL(FW_A_00091A18, void (*)(u32))(0x87u);
            } else {
                JP_TICKS = (u8)hw_cnt;
            }
            return;
        }
    } else {
        live_hp = cached_hp;
    }

    /* Path B: Heal persistent unacknowledged 0x099C64(12) -> 0x07AA6C drop. */
    pend = JP_PENDING;
    if ((pend & 0x80u) != 0u) {
        u32 pend_hp = (u32)(pend & 1u);
        if (pend_hp != live_hp) {
            JP_PENDING = 0u;
            JP_TICKS = 0u;
            return;
        }
        {
            u32 prev_pol = (u32)((ticks >> 4) & 1u);
            u32 ui_cnt = (u32)((ticks >> 2) & 0x03u);
            if (ui_cnt == 0u || prev_pol != pend_hp) {
                ui_cnt = 1u;
            } else {
                ui_cnt += 1u;
            }
            if (ui_cnt >= JR_RECONCILE_TICKS) {
                JP_PENDING = 0u;
                JP_TICKS = 0u;
                if (WORD(FW_SENSOR_STATE, 12u) != 0u) {
                    BYTE(FW_SENSOR_STATE, 1u) = (u8)live_hp;
                }
                jack_resume_on_jack(ui, live_hp);
            } else {
                JP_TICKS = (u8)((pend_hp << 4) | (ui_cnt << 2));
            }
        }
        return;
    }

    /* Idle: clear counters and opportunistically keep sensor cache aligned. */
    JP_TICKS = 0u;
    if (WORD(FW_SENSOR_STATE, 12u) != 0u) {
        BYTE(FW_SENSOR_STATE, 1u) = (u8)cached_hp;
    }
}

u32 jack_resume_set(u8 *settings, u32 tag, const u16 *value) {
    u8 *bridge, *prefs;
    u32 cur, next, v;
    if (!settings || tag != 0x70724944u || !value)
        return 0u;
    bridge = (u8 *)WORD(settings, 0x58u);
    prefs = bridge ? (u8 *)WORD(bridge, 0x00u) : (u8 *)0;
    if (!prefs)
        return 0u;
    cur = prefs[0xB3Fu];
    if (cur >= 3u)
        cur = 0u;
    v = *value;
    if (v == 0x283Fu) {
        next = (cur < 2u) ? (cur + 1u) : 0u;
    } else if (v == 0x61DDu) {
        next = 0u;
    } else if (v == 0x61DEu) {
        next = 1u;
    } else if (v == 0x27A2u) {
        next = 2u;
    } else {
        return 0u;
    }
    if (prefs[0xB3Fu] != next) {
        prefs[0xB3Fu] = (u8)next;
        JP_PAUSED = 0u;
        CALL(FW_A_000992B0, void (*)(u8 *))(prefs);
    }
    return 1u;
}
