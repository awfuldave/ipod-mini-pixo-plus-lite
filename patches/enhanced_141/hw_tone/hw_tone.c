/* PP5022 COP Shelving Biquad Tone Engine (Q2.30 DFI + 30-Bit Error Feedback
 * + Q15.16 Adaptive LP1) for iPod Mini 2G (Pixo OS 1.4.1).
 * Replaces stock clipping Settings -> EQ (Menu 0x278D[9]) in-place.
 * Persists in prefs[0xB3D..0xB3E] (0x00 = Flat 0 dB / Off). 136 B .bss, 0 B .data.
 */
#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef short s16;
typedef int s32;
typedef long long s64;

#define WORD(p, o) (*(volatile u32 *)((u8 *)(p) + (o)))
#define CALL(a, t) ((t)(a))

typedef struct {
    s32 b0, b1, b2, na1, na2;
    u32 k_lp1_q16;
    u32 flags;
} ToneCoeffBank;

typedef struct {
    s32 st_l[5];
    s32 st_r[5];
    s32 lp_l[2];
    s32 lp_r[2];
    u32 p_env;
    u32 alpha_cur;
    u32 reset_seq;
    u32 rate_mode;
} ToneCopState;

/* Uncached 0x1452xxxx shared + COP state (56 + 4 + 4 + 72 = 136 B .bss, 0 B .data). */
volatile ToneCoeffBank g_tone_bank[2];
volatile u32 g_tone_cfg;
volatile u32 g_tone_reset_seq;
ToneCopState g_tone_state;

extern void hw_tone_biquad_ch(s16 *pcm, u32 frames, const ToneCoeffBank *bank, s32 *st);
extern void hw_tone_biquad_mono(s16 *pcm, u32 frames, const ToneCoeffBank *bank, s32 *st);
extern void hw_tone_shelf1_ch(s16 *pcm, u32 frames, const ToneCoeffBank *bank, s32 *st);
extern void hw_tone_adaptive_ch(s16 *pcm, u32 frames, u32 k_lp1, u32 alpha_q14, s32 *lp_st);
extern void hw_tone_adaptive_mono(s16 *pcm, u32 frames, u32 k_lp1, u32 alpha_q14, s32 *lp_st);


/* 9 rates: 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 Hz (292 B .rodata total). */
static const u32 k_tan_bass[2][9] = {
    {13715784u, 9948400u, 9139440u, 6853422u, 4972493u, 4568396u, 3426153u, 2486033u, 2284033u},
    {21126329u, 15314813u, 14068106u, 10546858u, 7651185u, 7029230u, 5271395u, 3824816u, 3514013u},
};

static const u32 k_tan_treb[2][9] = {
    {1045487074u, 1045487074u, 1045487074u, 1045487074u, 583784850u, 464943848u, 268435456u, 172022114u, 154981283u},
    {1045487074u, 583784850u, 464943848u, 268435456u, 172022114u, 154981283u, 111189606u, 78630966u, 71927064u},
};

static const u32 k_gain_A[11] = {
    190037749u, 207176207u, 225860289u, 246229384u, 268435456u, 292644171u,
    319036137u, 347808249u, 379175160u, 413370879u, 450650522u,
};

static const u32 k_gain_invA[11] = {
    379175160u, 347808249u, 319036137u, 292644171u, 268435456u, 246229384u,
    225860289u, 207176207u, 190037749u, 174317054u, 159896839u,
};

static const u32 k_pre_q30[7] = {
    1073741824u, 903441152u, 760150995u, 639587354u, 538145692u, 452793170u, 380977973u,
};

static const u16 k_adap_alpha_q14[6] = {
    3088u, 6759u, 11122u, 16306u, 22469u, 29792u,
};

static const u16 k_lp1_130_q16[9] = {
    3186u, 2342u, 2158u, 1632u, 1192u, 1097u, 826u, 601u, 553u,
};

static int decode_step(u32 enc) {
    if (enc == 0u || enc >= 11u)
        return 0;
    return (enc <= 6u) ? (int)enc : ((int)enc - 11);
}

static u32 tone_udiv32(u32 num, u32 den) {
    u32 q = 0u;
    u32 bit = 1u;
    if (den == 0u || num < den)
        return 0u;
    while ((den & 0x80000000u) == 0u && (den << 1) <= num) {
        den <<= 1;
        bit <<= 1;
    }
    while (bit != 0u) {
        if (num >= den) {
            num -= den;
            q |= bit;
        }
        den >>= 1;
        bit >>= 1;
    }
    return q;
}

static u32 tone_udiv64_32(u64 num, u32 den) {
    u64 d = (u64)den;
    u64 q = 0ULL;
    u64 bit = 1ULL;
    if (den == 0u || num < d)
        return 0u;
    while ((d & 0x8000000000000000ULL) == 0ULL && (d << 1) <= num) {
        d <<= 1;
        bit <<= 1;
    }
    while (bit != 0ULL) {
        if (num >= d) {
            num -= d;
            q |= bit;
        }
        d >>= 1;
        bit >>= 1;
    }
    return (u32)q;
}

static s32 tone_sdiv64_32_round(s64 num, u32 den) {
    u64 half = (u64)den >> 1;
    if (num >= 0)
        return (s32)tone_udiv64_32((u64)num + half, den);
    return -(s32)tone_udiv64_32((u64)(-num) + half, den);
}

static u32 map_fs_idx(u32 fs) {
    if (fs <= 9512u) return 0u;
    if (fs <= 11512u) return 1u;
    if (fs <= 14000u) return 2u;
    if (fs <= 19025u) return 3u;
    if (fs <= 23025u) return 4u;
    if (fs <= 28000u) return 5u;
    if (fs <= 38050u) return 6u;
    if (fs <= 46050u) return 7u;
    return 8u;
}

static void hw_tone_synth_bank(ToneCoeffBank *out, u32 fs_idx, u32 b_raw, u32 t_raw) {
    u32 b_mode = (b_raw >> 4) & 3u;
    u32 t_freq = (t_raw >> 4) & 1u;
    int b_step = decode_step(b_raw & 0x0Fu);
    int t_step = decode_step(t_raw & 0x0Fu);
    u32 adap, has_b, has_t, alpha_max;
    int eff_b, pos;
    u32 g_pre;
    s32 B0, B1, A1, gT0, gT1, C1;

    if (b_mode >= 3u)
        b_mode = 0u;
    adap = (b_mode == 0u && b_step > 0) ? 1u : 0u;
    eff_b = adap ? 0 : b_step;
    has_b = (eff_b != 0) ? 1u : 0u;
    has_t = (t_step != 0) ? 1u : 0u;

    pos = 0;
    if (eff_b > pos)
        pos = eff_b;
    if (t_step > pos)
        pos = t_step;
    g_pre = k_pre_q30[pos];

    if (has_b) {
        u32 b_fidx = (b_mode == 2u) ? 1u : 0u;
        u32 Kb = k_tan_bass[b_fidx][fs_idx];
        u32 Ab = k_gain_A[eff_b + 4];
        u32 iAb = k_gain_invA[eff_b + 4];
        u32 KA = (u32)(((u64)Kb * (u64)Ab + (1ULL << 27)) >> 28);
        u32 KiA = (u32)(((u64)Kb * (u64)iAb + (1ULL << 27)) >> 28);
        u32 one = 1u << 28;
        u32 den_b = one + KiA;
        B0 = tone_sdiv64_32_round((s64)(one + KA) << 30, den_b);
        B1 = tone_sdiv64_32_round(((s64)KA - (s64)one) << 30, den_b);
        A1 = tone_sdiv64_32_round(((s64)KiA - (s64)one) << 30, den_b);
    } else {
        B0 = (s32)(1u << 30);
        B1 = 0;
        A1 = 0;
    }

    if (has_t) {
        u32 Kt = k_tan_treb[t_freq][fs_idx];
        u32 At = k_gain_A[t_step + 4];
        u32 iAt = k_gain_invA[t_step + 4];
        u32 den_t = iAt + Kt;
        gT0 = tone_sdiv64_32_round((s64)(At + Kt) * (s64)g_pre, den_t);
        gT1 = tone_sdiv64_32_round(((s64)Kt - (s64)At) * (s64)g_pre, den_t);
        C1 = tone_sdiv64_32_round(((s64)Kt - (s64)iAt) << 30, den_t);
    } else {
        gT0 = (s32)g_pre;
        gT1 = 0;
        C1 = 0;
    }

    out->b0 = (s32)(((s64)B0 * (s64)gT0 + (1LL << 29)) >> 30);
    out->b1 = (s32)(((s64)B0 * (s64)gT1 + (s64)B1 * (s64)gT0 + (1LL << 29)) >> 30);
    out->b2 = (s32)(((s64)B1 * (s64)gT1 + (1LL << 29)) >> 30);
    out->na1 = -(A1 + C1);
    out->na2 = -(s32)(((s64)A1 * (s64)C1 + (1LL << 29)) >> 30);
    out->k_lp1_q16 = (u32)k_lp1_130_q16[fs_idx];
    alpha_max = adap ? (u32)k_adap_alpha_q14[b_step - 1] : 0u;
    out->flags = has_t | (has_b << 1) | (adap << 2) | (fs_idx << 4) | (alpha_max << 16);
}


void hw_tone_sync_prefs(u8 *prefs) {
    u32 b_raw = prefs ? (u32)prefs[0xB3Du] : 0u;
    u32 t_raw = prefs ? (u32)prefs[0xB3Eu] : 0u;
    u32 b_mode = (b_raw >> 4) & 3u;
    u32 t_freq = (t_raw >> 4) & 1u;
    int b_step = decode_step(b_raw & 0x0Fu);
    int t_step = decode_step(t_raw & 0x0Fu);
    u32 b_enc = (b_step == 0) ? 0u : (b_raw & 0x0Fu);
    u32 t_enc = (t_step == 0) ? 0u : (t_raw & 0x0Fu);
    u32 b_clean, t_clean, fs_idx, old_cfg, next_idx, gen;
    ToneCoeffBank tmp;

    if (b_mode >= 3u)
        b_mode = 0u;
    b_clean = (b_mode << 4) | b_enc;
    t_clean = (t_freq << 4) | t_enc;

    if (b_step == 0 && t_step == 0) {
        g_tone_cfg = 0u;
        return;
    }

    fs_idx = (g_tone_state.rate_mode & 0x40u)
        ? (g_tone_state.rate_mode & 0x0Fu)
        : 7u;
    if (fs_idx >= 9u)
        fs_idx = 7u;

    hw_tone_synth_bank(&tmp, fs_idx, b_clean, t_clean);

    old_cfg = g_tone_cfg;
    next_idx = ((old_cfg >> 1) & 1u) ^ 1u;
    gen = ((old_cfg >> 24) + 1u) & 0xFFu;

    g_tone_bank[next_idx].b0 = tmp.b0;
    g_tone_bank[next_idx].b1 = tmp.b1;
    g_tone_bank[next_idx].b2 = tmp.b2;
    g_tone_bank[next_idx].na1 = tmp.na1;
    g_tone_bank[next_idx].na2 = tmp.na2;
    g_tone_bank[next_idx].k_lp1_q16 = tmp.k_lp1_q16;
    g_tone_bank[next_idx].flags = tmp.flags;
    __asm__ volatile("" ::: "memory");
    g_tone_cfg = (gen << 24) | (t_clean << 16) | (b_clean << 8) | (next_idx << 1) | 1u;
}

static void mirror_lr_state(u32 include_lp) {
    u32 i;
    for (i = 0u; i < 5u; ++i)
        g_tone_state.st_r[i] = g_tone_state.st_l[i];
    if (include_lp) {
        g_tone_state.lp_r[0] = g_tone_state.lp_l[0];
        g_tone_state.lp_r[1] = g_tone_state.lp_l[1];
    }
}

void hw_tone_process_pcm(u8 *queue, u32 bytes, u32 tone_cfg, u32 eff_iem_cfg) {
    u32 pcm_addr, fs, fs_idx, cfg2, cur_seq, prev_rm, adap, frames, use_mono;
    const volatile ToneCoeffBank *src;
    ToneCoeffBank bank;
    s16 *pcm;
    (void)eff_iem_cfg;

    if (!queue || bytes < 4u || (bytes & 3u) != 0u)
        return;
    if (queue[0x69u] != 0u || queue[0x95u] != 16u)
        return;
    if (queue[0x94u] != 1u && queue[0x94u] != 2u)
        return;

    pcm_addr = WORD(queue, 0xDCu);
    if (pcm_addr == 0u || (pcm_addr & 1u) != 0u)
        return;

    fs = WORD(queue, 0x8Cu);
    if (fs == 0u) {
        return;
    }

    fs_idx = map_fs_idx(fs);
    src = &g_tone_bank[(tone_cfg >> 1) & 1u];
    bank.b0 = src->b0;
    bank.b1 = src->b1;
    bank.b2 = src->b2;
    bank.na1 = src->na1;
    bank.na2 = src->na2;
    bank.k_lp1_q16 = src->k_lp1_q16;
    bank.flags = src->flags;
    __asm__ volatile("" ::: "memory");

    cfg2 = g_tone_cfg;
    if (cfg2 == 0u) {
        return;
    }
    if (cfg2 != tone_cfg || ((bank.flags >> 4) & 0x0Fu) != fs_idx) {
        hw_tone_synth_bank(&bank, fs_idx, (cfg2 >> 8) & 0xFFu, (cfg2 >> 16) & 0xFFu);
    }
    if ((bank.flags & 7u) == 0u) {
        return;
    }


    cur_seq = g_tone_reset_seq;
    prev_rm = g_tone_state.rate_mode;
    adap = (bank.flags >> 2) & 1u;
    if ((prev_rm & 0x40u) == 0u ||
        cur_seq != g_tone_state.reset_seq ||
        (prev_rm & 0x0Fu) != fs_idx ||
        ((prev_rm >> 4) & 1u) != adap) {
        u32 idx;
        for (idx = 0u; idx < 5u; ++idx) {
            g_tone_state.st_l[idx] = 0;
            g_tone_state.st_r[idx] = 0;
        }
        g_tone_state.lp_l[0] = 0;
        g_tone_state.lp_l[1] = 0;
        g_tone_state.lp_r[0] = 0;
        g_tone_state.lp_r[1] = 0;
        g_tone_state.p_env = 0u;
        g_tone_state.alpha_cur = 0u;
        g_tone_state.reset_seq = cur_seq;
    }
    g_tone_state.rate_mode = 0x40u | (adap << 4) | fs_idx;

    frames = bytes >> 2;
    pcm = (s16 *)pcm_addr;
    use_mono = (queue[0x94u] == 1u)
        ? 1u : 0u;

    if (adap == 0u) {
        if (use_mono) {
            hw_tone_biquad_mono(pcm, frames, &bank, g_tone_state.st_l);
            mirror_lr_state(0u);
        } else {
            hw_tone_biquad_ch(pcm, frames, &bank, g_tone_state.st_l);
            hw_tone_biquad_ch(pcm + 1, frames, &bank, g_tone_state.st_r);
        }
        return;
    }

    /* Adaptive Bass (b_mode == 0 && b_step > 0): run un-attenuated Stage 1 +
     * 16-frame peak contour + Stage 2 LP1 + saturation, then apply Q15 last!
     */
    {
        u32 pos = 0u;
        u32 p_env = g_tone_state.p_env;
        u32 alpha_cur = g_tone_state.alpha_cur;
        u32 alpha_max = bank.flags >> 16;
        u32 k_lp1 = bank.k_lp1_q16;
        u32 has_t = bank.flags & 1u;

        if (!has_t) {
            g_tone_state.st_l[0] = 0;
            g_tone_state.st_l[2] = 0;
            g_tone_state.st_l[4] = 0;
            g_tone_state.st_r[0] = 0;
            g_tone_state.st_r[2] = 0;
            g_tone_state.st_r[4] = 0;
        }

        while (pos < frames) {
            u32 n = frames - pos;
            if (n > 16u)
                n = 16u;
            s16 *sub = pcm + (pos << 1);
            u32 p_sub = 0u;
            u32 k;

            if (use_mono) {
                if (has_t) {
                    hw_tone_biquad_mono(sub, n, &bank, g_tone_state.st_l);
                } else {
                    for (k = 0u; k < n; ++k) {
                        s32 m = ((s32)sub[k << 1] + (s32)sub[(k << 1) + 1]) >> 1;
                        sub[k << 1] = (s16)m;
                    }
                }
                {
                    s32 wq = g_tone_state.lp_l[1] >> 16;
                    p_sub = (u32)(wq < 0 ? -wq : wq);
                }
                for (k = 0u; k < n; ++k) {
                    s32 v = (s32)sub[k << 1];
                    u32 av = (u32)(v < 0 ? -v : v);
                    if (av > p_sub)
                        p_sub = av;
                }
            } else {
                if (has_t) {
                    hw_tone_shelf1_ch(sub, n, &bank, g_tone_state.st_l);
                    hw_tone_shelf1_ch(sub + 1, n, &bank, g_tone_state.st_r);
                }
                {
                    s32 wl = g_tone_state.lp_l[1] >> 16;
                    s32 wr = g_tone_state.lp_r[1] >> 16;
                    u32 al = (u32)(wl < 0 ? -wl : wl);
                    u32 ar = (u32)(wr < 0 ? -wr : wr);
                    p_sub = (al > ar) ? al : ar;
                }
                for (k = 0u; k < (n << 1); ++k) {
                    s32 v = (s32)sub[k];
                    u32 av = (u32)(v < 0 ? -v : v);
                    if (av > p_sub)
                        p_sub = av;
                }
            }

            if (p_sub >= p_env) {
                p_env = p_sub;
            } else {
                p_env -= (p_env - p_sub) >> 8;
            }

            {
                u32 alpha_tgt;
                if (p_env == 0u) {
                    alpha_tgt = alpha_max;
                } else if (p_env >= 32760u) {
                    alpha_tgt = 0u;
                } else {
                    alpha_tgt = tone_udiv32((32760u - p_env) << 14, p_env);
                    if (alpha_tgt > alpha_max)
                        alpha_tgt = alpha_max;
                }
                if (alpha_tgt <= alpha_cur) {
                    alpha_cur = alpha_tgt;
                } else {
                    alpha_cur += (alpha_tgt - alpha_cur + 31u) >> 5;
                }
            }

            if (use_mono) {
                hw_tone_adaptive_mono(sub, n, k_lp1, alpha_cur, g_tone_state.lp_l);
            } else {
                hw_tone_adaptive_ch(sub, n, k_lp1, alpha_cur, g_tone_state.lp_l);
                hw_tone_adaptive_ch(sub + 1, n, k_lp1, alpha_cur, g_tone_state.lp_r);
            }
            pos += n;
        }
        g_tone_state.p_env = p_env;
        g_tone_state.alpha_cur = alpha_cur;
        if (use_mono)
            mirror_lr_state(1u);
    }
}

static u32 fmt_step_db(char *dst, int step, int with_unit) {
    u32 mag10, whole, frac, pos = 0u;
    if (step > 0) {
        dst[pos++] = '+';
        mag10 = (u32)step * 15u;
    } else if (step < 0) {
        dst[pos++] = '-';
        mag10 = (u32)(-step) * 15u;
    } else {
        if (with_unit) {
            dst[pos++] = '0';
            dst[pos++] = '.';
            dst[pos++] = '0';
            dst[pos++] = ' ';
            dst[pos++] = 'd';
            dst[pos++] = 'B';
            dst[pos] = '\0';
            return pos;
        }
        dst[pos++] = '0';
        dst[pos] = '\0';
        return pos;
    }
    whole = (mag10 * 205u) >> 11;
    frac = mag10 - whole * 10u;
    dst[pos++] = (char)('0' + whole);
    if (frac != 0u || with_unit) {
        dst[pos++] = '.';
        dst[pos++] = (char)('0' + frac);
    }
    if (with_unit) {
        dst[pos++] = ' ';
        dst[pos++] = 'd';
        dst[pos++] = 'B';
    }
    dst[pos] = '\0';
    return pos;
}

static char locale_initial(u32 str_id, char fallback) {
    void *rm = CALL(FW_A_00069B2C, void *(*)(void))();
    const char *s = rm ? CALL(FW_A_00073898, const char *(*)(void *, int))(rm, (int)str_id) : (const char *)0;
    return (s && s[0]) ? s[0] : fallback;
}

u32 hw_tone_get(u8 *settings, u32 prop, u32 *out_prid, char **out_cstr) {
    u8 *bridge, *prefs;
    u32 b_raw = 0u, t_raw = 0u;
    int b_step, t_step;

    if (prop < 0x61E0u || prop > 0x61E4u || !settings)
        return 0u;

    bridge = (u8 *)WORD(settings, 0x58u);
    prefs = bridge ? (u8 *)WORD(bridge, 0x00u) : (u8 *)0;
    if (prefs) {
        b_raw = prefs[0xB3Du];
        t_raw = prefs[0xB3Eu];
    }
    b_step = decode_step(b_raw & 0x0Fu);
    t_step = decode_step(t_raw & 0x0Fu);

    if (prop == 0x61E0u) {
        char *buf;
        u32 n;
        if (b_step == 0 && t_step == 0) {
            *out_prid = 0x27E4u;
            return 1u;
        }
        buf = (char *)(settings + 0x6Cu);
        buf[0] = locale_initial(0x61E1u, 'B');
        n = 1u + fmt_step_db(buf + 1, b_step, 0);
        buf[n++] = ' ';
        buf[n++] = locale_initial(0x61E2u, 'T');
        fmt_step_db(buf + n, t_step, 0);
        *out_prid = 0x27A1u;
        *out_cstr = buf;
        return 2u;
    }
    if (prop == 0x61E1u) {
        char *buf = (char *)(settings + 0x7Cu);
        fmt_step_db(buf, b_step, 1);
        *out_prid = (b_step == 0) ? 0x27E4u : 0x27A1u;
        *out_cstr = buf;
        return 2u;
    }
    if (prop == 0x61E2u) {
        char *buf = (char *)(settings + 0x88u);
        fmt_step_db(buf, t_step, 1);
        *out_prid = (t_step == 0) ? 0x27E4u : 0x27A1u;
        *out_cstr = buf;
        return 2u;
    }
    if (prop == 0x61E3u) {
        u32 mode = (b_raw >> 4) & 3u;
        if (mode >= 3u)
            mode = 0u;
        *out_prid = 0x61E6u + mode;
        return 1u;
    }
    *out_prid = (((t_raw >> 4) & 1u) == 0u) ? 0x61E9u : 0x61EAu;
    return 1u;
}

static void notify_settings_prop(u8 *settings, u32 prop) {
    u32 vt = WORD(settings, 0u);
    if (!vt)
        return;
    u32 rel = WORD(vt, 0x48u);
    CALL(vt + rel, void (*)(u8 *, u32, u32))(settings, 0x2A2A2A2Au, prop);
}

static void invalidate_focused_view(void) {
    u8 *vm = CALL(FW_A_0006966C, u8 *(*)(void))();
    u8 *focus = vm ? (u8 *)WORD(vm, 0x24u) : (u8 *)0;
    if (focus)
        CALL(FW_A_0008C2DC, void (*)(u8 *))(focus);
}

u32 hw_tone_set(u8 *settings, u32 tag, u32 prop, const u16 *value) {
    u8 *bridge, *prefs;
    u8 b_old, t_old, b_new, t_new;

    if (!settings || tag != 0x70724944u || !value || *value != 0x283Fu)
        return 0u;
    if (prop < 0x61E1u || prop > 0x61E5u)
        return 0u;

    bridge = (u8 *)WORD(settings, 0x58u);
    prefs = bridge ? (u8 *)WORD(bridge, 0x00u) : (u8 *)0;
    if (!prefs)
        return 0u;

    b_old = prefs[0xB3Du];
    t_old = prefs[0xB3Eu];
    b_new = b_old;
    t_new = t_old;

    if (prop == 0x61E1u) {
        u32 enc = b_old & 0x0Fu;
        u32 mode = (b_old >> 4) & 3u;
        if (mode >= 3u) mode = 0u;
        enc = (enc < 10u) ? (enc + 1u) : 0u;
        b_new = (u8)((mode << 4) | enc);
    } else if (prop == 0x61E2u) {
        u32 enc = t_old & 0x0Fu;
        u32 tf = (t_old >> 4) & 1u;
        enc = (enc < 10u) ? (enc + 1u) : 0u;
        t_new = (u8)((tf << 4) | enc);
    } else if (prop == 0x61E3u) {
        u32 enc = b_old & 0x0Fu;
        u32 mode = (b_old >> 4) & 3u;
        if (enc >= 11u) enc = 0u;
        mode = (mode < 2u) ? (mode + 1u) : 0u;
        b_new = (u8)((mode << 4) | enc);
    } else if (prop == 0x61E4u) {
        u32 enc = t_old & 0x0Fu;
        u32 tf = ((t_old >> 4) & 1u) ^ 1u;
        if (enc >= 11u) enc = 0u;
        t_new = (u8)((tf << 4) | enc);
    } else {
        b_new = 0u;
        t_new = 0u;
    }

    if (b_new != b_old || t_new != t_old) {
        prefs[0xB3Du] = b_new;
        prefs[0xB3Eu] = t_new;
        hw_tone_sync_prefs(prefs);
        CALL(FW_A_000992B0, void (*)(u8 *))(prefs);
        notify_settings_prop(settings, 0x61E0u);
        if (prop == 0x61E5u) {
            notify_settings_prop(settings, 0x61E1u);
            notify_settings_prop(settings, 0x61E2u);
            notify_settings_prop(settings, 0x61E3u);
            notify_settings_prop(settings, 0x61E4u);
            invalidate_focused_view();
        }
    }
    return 1u;
}
