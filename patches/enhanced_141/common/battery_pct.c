/* Shared 1% (0..100%) PCF50606 curve interpolator, Q4 EMA filter,
 * Microdrive spin-up blanker, and monotonic discharge/charge ratchets for Mini 2G/1G 1.4.1.
 */
#include "fw_addrs.h"
#include "battery_pct.h"

#define BATT_FLAG_SKIP_ADC   0x80u
#define BATT_FLAG_18A1_ZERO  0x40u
#define BATT_HOLDOFF_MASK    0x0Fu
#define BATT_HOLDOFF_MAX     6u

BattPctState g_batt_state;

static u32 batt_div_pct(u32 num, u32 den) {
    u32 q = 0u;
    u32 d = den << 6;
    u32 bit = 64u;
    do {
        if (num >= d) {
            num -= d;
            q |= bit;
        }
        d >>= 1;
        bit >>= 1;
    } while (bit != 0u);
    return q;
}

u32 batt_adc_q4_to_pct(u32 adc_q4) {
    u32 hw_ver = CALL(FW_A_001056F4, u32 (*)(void))() >> 16;
    const volatile u16 *tbl = (hw_ver == 7u)
        ? (const volatile u16 *)FW_A_103902C2
        : (const volatile u16 *)FW_A_103902A4;
    u32 lo0 = (u32)tbl[0] << 4;
    u32 hi14 = (u32)tbl[14] << 4;
    u32 k;

    if (lo0 == 0u || hi14 <= lo0 || adc_q4 <= lo0)
        return 0u;
    if (adc_q4 >= hi14)
        return 100u;

    for (k = 0u; k < 14u; k++) {
        u32 lo = (u32)tbl[k] << 4;
        u32 hi = (u32)tbl[k + 1u] << 4;
        if (adc_q4 < hi) {
            u32 span, num, pct;
            if (hi <= lo)
                return batt_div_pct(k * 100u + 7u, 14u);
            span = hi - lo;
            num = (k * span + (adc_q4 - lo)) * 100u + 7u * span;
            pct = batt_div_pct(num, 14u * span);
            return (pct > 100u) ? 100u : pct;
        }
    }
    return 100u;
}

void batt_pct_mark_skip_adc_once(void) {
    g_batt_state.flags_holdoff = (u8)(g_batt_state.flags_holdoff | BATT_FLAG_SKIP_ADC);
}

static void batt_pct_raw_state(void *ui, u32 *out_ext_or_chg, u32 *out_charge_st) {
    u32 ext_raw = ui ? ((CALL(FW_A_0006F26C, u32 (*)(void *))(ui) != 0u) ? 1u : 0u) : 0u;
    u32 charge_st = ui ? CALL(FW_A_0006F214, u32 (*)(void *))(ui) : 0u;
    u32 ext_or_chg = (ext_raw != 0u || charge_st == 1u) ? 1u : 0u;
    if (!ext_or_chg)
        charge_st = 0u;
    if (out_ext_or_chg)
        *out_ext_or_chg = ext_or_chg;
    if (out_charge_st)
        *out_charge_st = charge_st;
}

void batt_pct_get_state(void *ui, u32 *out_ext_or_chg, u32 *out_charge_st) {
    u32 ext_or_chg = 0u;
    u32 charge_st = 0u;
    batt_pct_raw_state(ui, &ext_or_chg, &charge_st);
    if (ext_or_chg != 0u && charge_st == 3u && g_batt_state.seeded != 0u && g_batt_state.disp_pct < 88u)
        charge_st = 1u;
    if (out_ext_or_chg)
        *out_ext_or_chg = ext_or_chg;
    if (out_charge_st)
        *out_charge_st = charge_st;
}

u32 batt_pct_poll_sample(void *ui, u32 *out_ext) {
    u32 ext_bit = 0u;
    u32 wake_reset = ui ? (BYTE(ui, 0x18A1u) == 0u) : 1u;
    u32 cur_18a1_zero = wake_reset ? BATT_FLAG_18A1_ZERO : 0u;
    u32 prev_18a1_bit = g_batt_state.flags_holdoff & BATT_FLAG_18A1_ZERO;
    u32 charge_st = 0u;
    u32 holdoff = g_batt_state.flags_holdoff & BATT_HOLDOFF_MASK;
    u32 hdd_active;
    u32 raw_adc = 0u;
    u32 raw_q4, raw_pct, ema_q4, cand_pct, disp;
    u32 unpolled_chg, is_seed;

    batt_pct_raw_state(ui, &ext_bit, &charge_st);
    if (out_ext)
        *out_ext = ext_bit;

    /* Safeguard B: Clear BATT_FLAG_SKIP_ADC; only return early if already seeded
     * in the same power state so an unseeded state never returns 0%.
     */
    if ((g_batt_state.flags_holdoff & BATT_FLAG_SKIP_ADC) != 0u) {
        g_batt_state.flags_holdoff = (u8)(holdoff | prev_18a1_bit);
        if (g_batt_state.seeded != 0u && ext_bit == (u32)g_batt_state.last_ext) {
            if (ext_bit != 0u && charge_st == 3u && g_batt_state.disp_pct >= 88u)
                g_batt_state.disp_pct = 100u;
            return (u32)g_batt_state.disp_pct;
        }
    }

    hdd_active = (CALL(FW_A_0006B470, u32 (*)(void))() != 0u) ? 1u : 0u;
    if (g_batt_state.seeded != 0u && !wake_reset && ext_bit == (u32)g_batt_state.last_ext) {
        if (hdd_active != 0u && holdoff < BATT_HOLDOFF_MAX) {
            g_batt_state.flags_holdoff = (u8)((holdoff + 1u) | prev_18a1_bit);
            if (ext_bit != 0u && charge_st == 3u && g_batt_state.disp_pct >= 88u)
                g_batt_state.disp_pct = 100u;
            return (u32)g_batt_state.disp_pct;
        }
    }
    if (hdd_active == 0u || wake_reset || g_batt_state.seeded == 0u)
        holdoff = 0u;
    g_batt_state.flags_holdoff = (u8)(holdoff | prev_18a1_bit);

    if (CALL(FW_A_0010600C, u32 (*)(u32 *))(&raw_adc) != 0u) {
        if (g_batt_state.seeded != 0u) {
            if (ext_bit != 0u && charge_st == 3u && g_batt_state.disp_pct >= 88u)
                g_batt_state.disp_pct = 100u;
            return (u32)g_batt_state.disp_pct;
        }
        return 100u;
    }
    if (raw_adc > 1023u)
        raw_adc = 1023u;
    raw_q4 = raw_adc << 4;
    raw_pct = batt_adc_q4_to_pct(raw_q4);

    if (ext_bit != 0u && charge_st == 3u) {
        if (raw_pct < 88u && !(g_batt_state.seeded != 0u && g_batt_state.disp_pct >= 88u))
            charge_st = 1u;
    }

    unpolled_chg = (g_batt_state.seeded != 0u && ext_bit == 0u &&
                    g_batt_state.last_ext == 0u &&
                    (raw_pct >= (u32)g_batt_state.disp_pct + 25u ||
                     (raw_pct >= 94u && raw_pct >= (u32)g_batt_state.disp_pct + 12u)))
                   ? 1u : 0u;

    is_seed = (g_batt_state.seeded == 0u || wake_reset || unpolled_chg ||
               (ext_bit == 0u && g_batt_state.last_ext != 0u)) ? 1u : 0u;

    if (is_seed) {
        ema_q4 = raw_q4;
    } else {
        u32 prev_ema = g_batt_state.ema_adc_q4;
        if (raw_q4 < prev_ema)
            ema_q4 = (prev_ema * 3u + raw_q4) >> 2;
        else if (raw_q4 > prev_ema)
            ema_q4 = (prev_ema * 3u + raw_q4 + 3u) >> 2;
        else
            ema_q4 = prev_ema;
    }

    cand_pct = batt_adc_q4_to_pct(ema_q4);

    /* Safeguard A: 99% CV-taper cap & non-decreasing charging ratchet while actively
     * charging (charge_st == 1); 100% on charge termination (charge_st == 3);
     * cand_pct when external idle; monotonic discharge ratchet when unplugged.
     */
    if (ext_bit != 0u) {
        if (charge_st == 3u) {
            disp = 100u;
        } else if (charge_st == 1u) {
            if (cand_pct > 99u)
                cand_pct = 99u;
            if (g_batt_state.seeded != 0u && !wake_reset &&
                g_batt_state.last_ext != 0u && cand_pct < (u32)g_batt_state.disp_pct)
                disp = (u32)g_batt_state.disp_pct;
            else
                disp = cand_pct;
        } else {
            disp = cand_pct;
        }
    } else if (is_seed) {
        disp = cand_pct;
    } else {
        u32 prev_disp = g_batt_state.disp_pct;
        disp = (cand_pct < prev_disp) ? cand_pct : prev_disp;
    }

    g_batt_state.ema_adc_q4 = (u16)ema_q4;
    g_batt_state.seeded = 1u;
    g_batt_state.disp_pct = (u8)disp;
    g_batt_state.last_ext = (u8)ext_bit;
    g_batt_state.flags_holdoff = (u8)(holdoff | cur_18a1_zero);
    return disp;
}

u32 batt_pct_get_current(void *ui) {
    u32 ext_bit = 0u;
    u32 charge_st = 0u;
    u32 cur_18a1_zero = (ui ? (BYTE(ui, 0x18A1u) == 0u) : 1u) ? BATT_FLAG_18A1_ZERO : 0u;
    u32 last_18a1_zero = g_batt_state.flags_holdoff & BATT_FLAG_18A1_ZERO;
    batt_pct_get_state(ui, &ext_bit, &charge_st);
    if (cur_18a1_zero == 0u && last_18a1_zero != 0u)
        g_batt_state.flags_holdoff = (u8)(g_batt_state.flags_holdoff & ~BATT_FLAG_18A1_ZERO);
    if (!(cur_18a1_zero != 0u && last_18a1_zero == 0u) &&
        g_batt_state.seeded != 0u && ext_bit == (u32)g_batt_state.last_ext) {
        if (ext_bit != 0u && charge_st == 3u)
            return 100u;
        return (u32)g_batt_state.disp_pct;
    }
    return batt_pct_poll_sample(ui, (u32 *)0);
}

void batt_pct_format_buf(u32 pct, char *buf) {
    if (pct >= 100u) {
        buf[0] = '1'; buf[1] = '0'; buf[2] = '0'; buf[3] = '%'; buf[4] = '\0';
    } else if (pct >= 10u) {
        u32 tens = (pct * 205u) >> 11;
        u32 ones = pct - tens * 10u;
        buf[0] = (char)('0' + tens); buf[1] = (char)('0' + ones); buf[2] = '%'; buf[3] = '\0';
    } else {
        buf[0] = (char)('0' + pct); buf[1] = '%'; buf[2] = '\0';
    }
}

void batt_pct_format_current(void *ui, char *buf) {
    batt_pct_format_buf(batt_pct_get_current(ui), buf);
}
