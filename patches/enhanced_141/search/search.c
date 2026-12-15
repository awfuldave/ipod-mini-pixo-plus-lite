/* Phase 35B/35F Clean-Room Music -> Search (View 0x6123 / BitmapView 0x6129)
 * for iPod Mini 2G (PP5022) & Mini 1G (PP5020), Pixo OS 1.4.1.
 *
 * - 2bpp 138x91 unified canvas (y = 19..109; header + y = 18 hairline intact)
 * - Zero-I/O UTF-16LE 'strc' streaming scanner (NFC + NFD + digram folding)
 * - 2-tier ranking (word-prefix ahead of substring), Artists -> Albums -> Songs
 * - Strict <=256 song narrowing guard + u32 pure-ASCII fast path
 * - Pixel-scrolled GrafPort-clipped character ribbon, 10px stock ScrollBar & marquee
 * - Zero .data, zero runtime / or % (__aeabi_*div* banned), zero blx,
 *   <96 B C stack frames inside ScriptVM callbacks (4 KiB stack budget).
 */
#include "../common/fw_addrs.h"

#ifndef SRCH_OPEN_ATOM
#error "SRCH_OPEN_ATOM must be defined by the build script to match TCmd 0x2380"
#endif

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef signed short   s16;
typedef signed int     i32;
typedef u16 __attribute__((__may_alias__)) srch_u16_alias;

#define CALL(addr, type) ((type)(addr))
#define BYTE(p, n)       (*(volatile u8 *)((u8 *)(p) + (n)))
#define HALF(p, n)       (*(volatile u16 *)((u8 *)(p) + (n)))
#define WORD(p, n)       (*(volatile u32 *)((u8 *)(p) + (n)))
#define SWORD(p, n)      (*(volatile i32 *)((const u8 *)(p) + (n)))
#define PTR(p, n)        (*(void *volatile *)((u8 *)(p) + (n)))

#define SRCH_VIEW_ID         0x6123u
#define SRCH_BMP_ID          0x6129u
#define SRCH_STR_SEARCH      0x6124u
#define SRCH_STR_MATCHES     0x6125u
#define SRCH_STR_NOMATCH     0x6126u
#define SRCH_STR_CLR         0x6127u
#define SRCH_STR_DONE        0x6128u

#define SRCH_ACT_LEAVE       0x6126u
#define SRCH_ACT_HOLD_SELECT 0x6127u
#define SRCH_ACT_IS_RESULTS  0x6128u
#define SRCH_ACT_ENTER       0x6129u
#define SRCH_ACT_FRESH       0x612Au
#define SRCH_ACT_MENU        0x612Cu
#define SRCH_ACT_SELECT      0x612Du
#define SRCH_ACT_NEXT        0x612Eu
#define SRCH_ACT_PREV        0x612Fu

#define SRCH_CMD_WHEEL       (((u32)(SRCH_OPEN_ATOM) + 10u) * 4u + 2u)

#define SRCH_STR_4CC         0x53747220u /* 'Str ' */
#define SRCH_BMAP_4CC        0x424D6170u /* 'BMap' */
#define SRCH_WHEEL_4CC       0x5765656Cu /* 'Weel' */
#define SRCH_TIME_4CC        0x74696D65u /* 'time' */
#define SRCH_STRC_MAGIC      0x73747263u /* 'strc' */

#define SRCH_MODE_DOCK       0u
#define SRCH_MODE_RESULTS    1u

#define SRCH_HIT_ARTIST      0u
#define SRCH_HIT_ALBUM       1u
#define SRCH_HIT_SONG        2u

#define SRCH_TIER_SUBSTRING  1u
#define SRCH_TIER_PREFIX     2u

#define SRCH_MAX_QUERY       24u
#define SRCH_MAX_HITS        64u
#define SRCH_MAX_CAND        256u
#define SRCH_SLOT_CLR        36u
#define SRCH_SLOT_DONE       37u
#define SRCH_SLOT_MAX        37u
#define SRCH_WHEEL_DETENT    4

#define SRCH_COL_WHITE       0x00FFFFFFu
#define SRCH_COL_LTGREY      0x00AAAAAAu
#define SRCH_COL_DKGREY      0x00555555u
#define SRCH_COL_BLACK       0x00000000u

#ifdef SEARCH_WITH_SCREEN_LOCK
extern volatile u32 g_screen_locked;
#endif
#ifdef SEARCH_WITH_GAPLESS
extern volatile u32 gapless_handoff_state[];
#endif
#ifdef SEARCH_WITH_PLAY_NEXT
extern int play_next_dispatch(u8 *music_ui, int op);
#endif

#ifdef SEARCH_NEXT_DISP_LYRICS
extern int lyrics_dispatch(u32 command, void *event);
#endif
#ifdef SEARCH_NEXT_DISP_SCREEN_LOCK
extern int screen_lock_dispatch(u32 command, void *event);
#endif
#ifdef SEARCH_NEXT_DISP_STOPWATCH
extern int stopwatch_dispatch(u32 command, void *event);
#endif
#ifdef SEARCH_NEXT_DISP_POMODORO
extern int pomo_dispatch(u32 command, void *event);
#endif

#ifdef SEARCH_NEXT_UI_LYRICS
extern int lyrics_ui_event(void *owner, void *event);
#endif
#ifdef SEARCH_NEXT_UI_SCREEN_LOCK
extern int screen_lock_ui_event(void *owner, void *event);
#endif
#ifdef SEARCH_NEXT_UI_STOPWATCH
extern int stopwatch_ui_event(void *owner, void *event);
#endif
#ifdef SEARCH_NEXT_UI_POMODORO
extern int pomo_ui_event(void *owner, void *event);
#endif
#ifdef SEARCH_NEXT_UI_UP_NEXT
extern int up_next_ui_event(void *owner, void *event);
#endif

typedef struct {
    u8  type;
    u8  tier;
    u16 idx;
} SearchHit;

typedef struct {
    u32       db_ptr;         /* +0x000: WORD(query, 0xA70) */
    SearchHit hits[64];       /* +0x004: 256 B */
    u16       song_cand[256]; /* +0x104: 512 B progressive narrowing cache */
    char      query[25];      /* +0x304: NUL-terminated ASCII query (0..24) */
    char      narrow_q[25];   /* +0x31D: prefix owning song_cand[] */
    u16       song_cand_cnt;  /* +0x336: 0..256 */
    s16       wheel_acc;      /* +0x338: Click Wheel accumulator */
    u8        qlen;           /* +0x33A: 0..24 */
    u8        narrow_len;     /* +0x33B: 0..24 */
    u8        narrow_valid;   /* +0x33C: 1 only if song_cand[] is complete (<=256) */
    u8        mode;           /* +0x33D: 0 = MODE_DOCK, 1 = MODE_RESULTS */
    u8        visible;        /* +0x33E: 1 while View 0x6123 is active */
    u8        drilled_dirty;  /* +0x33F: 1 when MusicQuery filters need reset */
    u8        dock_sel;         /* +0x340: 0..37 */
    u8        marquee_phase;    /* +0x341: 0=start_hold, 1=scroll, 2=end_hold */
    u8        hit_count;        /* +0x342: 0..64 */
    u8        res_sel;          /* +0x343: 0..63 */
    u8        res_top;          /* +0x344: 0..59 */
    u8        swallow_sel_up;   /* +0x345: swallow Select release after Hold-Select */
    u8        btn_w_clr;        /* +0x346: cached [clr] box width (>=24) */
    u8        btn_w_done;       /* +0x347: cached [Done] box width (>=24) */
    u16       ribbon_scroll_px; /* +0x348: pixel camera in [0 .. total_ribbon_px - 132] */
    u16       marquee_px;       /* +0x34A: horizontal pixel offset for selected row */
    u16       marquee_max_px;   /* +0x34C: sel_text_w - avail_w when overflowing */
    u8        timer_ready;      /* +0x34E: 1 once ui_timer is initialized */
    u8        timer_active;     /* +0x34F: 1 while ui_timer is armed */
    u32       ui_timer[10];     /* +0x350..0x377: 40 B Pixo 0x2500 UI timer */
    char      row_utf8[88];     /* +0x378..0x3CF: shared paint / lo 44 u16s of t1_idx[64] */
} SearchState;

_Static_assert(sizeof(SearchState) == 976u, "SearchState must be 976 bytes");

/* {tick_ms, step_px, hold_50ms} indexed by prefs[0xB22] bits 1..3 (0..3; 4=Off) */
static const u32 k_style_espy10b[4] = {0x252Fu, 10u, 0u, 1u};
static const u32 k_style_espy10[4]  = {0x252Fu, 10u, 0u, 0u};
static const u8  k_marq_cfg[4][3] = {
    { 140u, 8u, 19u }, /* 0: Normal (950 ms hold) */
    { 140u, 4u, 20u }, /* 1: Slow  (1000 ms hold) */
    { 100u, 8u, 15u }, /* 2: Fast   (750 ms hold) */
    {  70u, 8u,  9u }, /* 3: Faster (450 ms hold) */
};

SearchState g_search;

typedef struct {
    const u16 *s;
    u32 len;
    u32 idx;
    u8  pending;
} FoldCursor;

/* 192-byte LUT mapping U+00C0..U+017F to lowercase ASCII (bit 7 = digram lead). */
static const u8 k_fold_00c0_017f[192] = {
    'a',  'a',  'a',  'a',  'a',  'a',  0xE1, 'c',  'e',  'e',  'e',  'e',  'i',  'i',  'i',  'i',
    'd',  'n',  'o',  'o',  'o',  'o',  'o',  'x',  'o',  'u',  'u',  'u',  'u',  'y',  0xF4, 0xF3,
    'a',  'a',  'a',  'a',  'a',  'a',  0xE1, 'c',  'e',  'e',  'e',  'e',  'i',  'i',  'i',  'i',
    'd',  'n',  'o',  'o',  'o',  'o',  'o',  '/',  'o',  'u',  'u',  'u',  'u',  'y',  0xF4, 'y',
    'a',  'a',  'a',  'a',  'a',  'a',  'c',  'c',  'c',  'c',  'c',  'c',  'c',  'c',  'd',  'd',
    'd',  'd',  'e',  'e',  'e',  'e',  'e',  'e',  'e',  'e',  'e',  'e',  'g',  'g',  'g',  'g',
    'g',  'g',  'g',  'g',  'h',  'h',  'h',  'h',  'i',  'i',  'i',  'i',  'i',  'i',  'i',  'i',
    'i',  'i',  0xE9, 0xE9, 'j',  'j',  'k',  'k',  'k',  'l',  'l',  'l',  'l',  'l',  'l',  'l',
    'l',  'l',  'l',  'n',  'n',  'n',  'n',  'n',  'n',  'n',  'n',  'n',  'o',  'o',  'o',  'o',
    'o',  'o',  0xEF, 0xEF, 'r',  'r',  'r',  'r',  'r',  'r',  's',  's',  's',  's',  's',  's',
    's',  's',  't',  't',  't',  't',  't',  't',  'u',  'u',  'u',  'u',  'u',  'u',  'u',  'u',
    'u',  'u',  'u',  'u',  'w',  'w',  'y',  'y',  'y',  'z',  'z',  'z',  'z',  'z',  'z',  's',
};

typedef struct {
    u8  base;
    u8  mark;
    u16 nfc;
} NfcRule;

static const NfcRule k_nfc_rules[] = {
    {'A', 0x00u, 0x00C0u}, {'A', 0x01u, 0x00C1u}, {'A', 0x02u, 0x00C2u},
    {'A', 0x03u, 0x00C3u}, {'A', 0x08u, 0x00C4u}, {'A', 0x0Au, 0x00C5u},
    {'C', 0x27u, 0x00C7u},
    {'E', 0x00u, 0x00C8u}, {'E', 0x01u, 0x00C9u}, {'E', 0x02u, 0x00CAu}, {'E', 0x08u, 0x00CBu},
    {'I', 0x00u, 0x00CCu}, {'I', 0x01u, 0x00CDu}, {'I', 0x02u, 0x00CEu}, {'I', 0x08u, 0x00CFu},
    {'N', 0x03u, 0x00D1u},
    {'O', 0x00u, 0x00D2u}, {'O', 0x01u, 0x00D3u}, {'O', 0x02u, 0x00D4u},
    {'O', 0x03u, 0x00D5u}, {'O', 0x08u, 0x00D6u},
    {'U', 0x00u, 0x00D9u}, {'U', 0x01u, 0x00DAu}, {'U', 0x02u, 0x00DBu}, {'U', 0x08u, 0x00DCu},
    {'Y', 0x01u, 0x00DDu},
    {'a', 0x00u, 0x00E0u}, {'a', 0x01u, 0x00E1u}, {'a', 0x02u, 0x00E2u},
    {'a', 0x03u, 0x00E3u}, {'a', 0x08u, 0x00E4u}, {'a', 0x0Au, 0x00E5u},
    {'c', 0x27u, 0x00E7u},
    {'e', 0x00u, 0x00E8u}, {'e', 0x01u, 0x00E9u}, {'e', 0x02u, 0x00EAu}, {'e', 0x08u, 0x00EBu},
    {'i', 0x00u, 0x00ECu}, {'i', 0x01u, 0x00EDu}, {'i', 0x02u, 0x00EEu}, {'i', 0x08u, 0x00EFu},
    {'n', 0x03u, 0x00F1u},
    {'o', 0x00u, 0x00F2u}, {'o', 0x01u, 0x00F3u}, {'o', 0x02u, 0x00F4u},
    {'o', 0x03u, 0x00F5u}, {'o', 0x08u, 0x00F6u},
    {'u', 0x00u, 0x00F9u}, {'u', 0x01u, 0x00FAu}, {'u', 0x02u, 0x00FBu}, {'u', 0x08u, 0x00FCu},
    {'y', 0x01u, 0x00FDu}, {'y', 0x08u, 0x00FFu},
};

__attribute__((noinline)) u32 search_udiv(u32 num, u32 den) {
    if (den == 0u) return 0u;
    u32 q = 0u;
    u32 r = 0u;
    for (i32 bit = 31; bit >= 0; --bit) {
        r = (r << 1) | ((num >> (u32)bit) & 1u);
        if (r >= den) {
            r -= den;
            q |= (1u << (u32)bit);
        }
    }
    return q;
}

static inline u32 search_is_locked(void) {
#ifdef SEARCH_WITH_SCREEN_LOCK
    return g_screen_locked != 0u ? 1u : 0u;
#else
    return 0u;
#endif
}

static inline void *search_renderer(void) {
    return CALL(FW_A_000623FC, void *(*)(u32))(0x2500u);
}

static void search_invalidate_owner(void *owner) {
    if (owner)
        CALL(FW_A_000397C8, void (*)(void *, u32, u32))(owner, SRCH_BMAP_4CC, SRCH_BMP_ID);
}

static void search_invalidate(void) {
    search_invalidate_owner(search_renderer());
}

static u32 search_text_speed_mode(void) {
    u8 *ui = *(u8 *volatile *)FW_A_1041E7B4;
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *prefs = query ? (u8 *)WORD(query, 0x00u) : (u8 *)0;
    if (!prefs)
        prefs = *(u8 *volatile *)FW_A_10419D18;
    if (!prefs)
        return 0u;
    u32 mode = ((u32)BYTE(prefs, 0xB22u) >> 1) & 7u;
    return (mode > 4u) ? 0u : mode;
}

static void search_stop_timer(void) {
    if (g_search.timer_ready != 0u)
        CALL(FW_A_000CC7F4, void (*)(void *))(g_search.ui_timer);
    g_search.timer_active = 0u;
}

static void search_reset_marquee(void) {
    search_stop_timer();
    g_search.marquee_px = 0u;
    g_search.marquee_max_px = 0u;
    g_search.marquee_phase = 0u;
}

static void search_arm_timer_ms(void *owner, u32 ms) {
    if (!owner)
        return;
    if (ms == 0u)
        ms = 140u;
    if (g_search.timer_ready == 0u || g_search.ui_timer[8] != (u32)owner) {
        if (g_search.timer_ready != 0u)
            CALL(FW_A_000CC7F4, void (*)(void *))(g_search.ui_timer);
        CALL(FW_A_00087184, void (*)(void *, void *, u32))(owner, g_search.ui_timer, 0u);
        g_search.timer_ready = 1u;
    }
    CALL(FW_A_000C6DB4, void (*)(void *, u32))(g_search.ui_timer, ms);
    CALL(FW_A_000CBA30, void (*)(void *))(g_search.ui_timer);
    g_search.timer_active = 1u;
}

static inline u32 search_is_sep(u8 c) {
    return (c == ' ' || c == '-' || c == '/' || c == '(' || c == '[' || c == '.' || c == '_') ? 1u : 0u;
}

static inline u8 search_fold_ascii_char(u8 u) {
    if (u >= 'A' && u <= 'Z') return (u8)(u | 0x20u);
    if (u == '\t' || u == '\r' || u == '\n') return ' ';
    return u;
}

static u8 search_next_folded_ascii(FoldCursor *fc) {
    if (fc->pending != 0u) {
        u8 c = fc->pending;
        fc->pending = 0u;
        return c;
    }
    while (fc->idx < fc->len) {
        u32 u = (u32)fc->s[fc->idx++];
        if (u < 0x0080u) {
            if (u == 0u) break;
            return search_fold_ascii_char((u8)u);
        }
        if ((u >= 0x0300u && u <= 0x036Fu) || u == 0x00ADu ||
            (u >= 0x200Bu && u <= 0x200Fu) || u == 0xFEFFu)
            continue;
        if (u >= 0x00C0u && u <= 0x017Fu) {
            u8 m = k_fold_00c0_017f[u - 0x00C0u];
            if ((m & 0x80u) != 0u) {
                u8 c1 = (u8)(m & 0x7Fu);
                fc->pending = (c1 == 's') ? 's' : ((c1 == 't') ? 'h' : ((c1 == 'i') ? 'j' : 'e'));
                return c1;
            }
            return m;
        }
        if (u == 0x1E9Eu) { fc->pending = 's'; return 's'; }
        if (u == 0x00A0u || (u >= 0x2000u && u <= 0x200Au) || u == 0x202Fu) return ' ';
        if (u >= 0x2010u && u <= 0x2015u) return '-';
        if ((u >= 0x2018u && u <= 0x201Bu) || u == 0x02BCu) return '\'';
        if (u >= 0xD800u && u <= 0xDBFFu && fc->idx < fc->len &&
            fc->s[fc->idx] >= 0xDC00u && fc->s[fc->idx] <= 0xDFFFu)
            fc->idx++;
        return '_';
    }
    return 0u;
}

__attribute__((noinline)) static u32 search_match_utf16_slow(const u16 *s, u32 len, const char *q, u32 qlen) {
    FoldCursor cur = {s, len, 0u, 0u};
    u8 prev = ' ';
    u32 sub = 0u;
    for (;;) {
        u8 c = search_next_folded_ascii(&cur);
        if (c == 0u) break;
        if (c == (u8)q[0]) {
            FoldCursor probe = cur;
            u32 k = 1u;
            while (k < qlen) {
                if (search_next_folded_ascii(&probe) != (u8)q[k]) break;
                k++;
            }
            if (k == qlen) {
                if (search_is_sep(prev)) return SRCH_TIER_PREFIX;
                sub = SRCH_TIER_SUBSTRING;
            }
        }
        prev = c;
    }
    return sub;
}

static u32 search_ascii_probe(const u16 *s, u32 len, u32 pos, const char *q, u32 qlen, u32 *non_ascii) {
    if (pos + qlen > len) {
        for (u32 j = pos; j < len; ++j) {
            if ((s[j] & 0xFF80u) != 0u) {
                *non_ascii = 1u;
                return 0u;
            }
        }
        return 0u;
    }
    for (u32 k = 1u; k < qlen; ++k) {
        u32 d = (u32)s[pos + k];
        if ((d & 0xFF80u) != 0u) {
            *non_ascii = 1u;
            return 0u;
        }
        if (d == 0u || search_fold_ascii_char((u8)d) != (u8)q[k]) return 0u;
    }
    return 1u;
}

extern u32 search_ascii_reject_u16(const u16 *s, u32 len, u32 q0);

__attribute__((noinline)) static u32 search_match_ascii_full(const u16 *s, u32 len, const char *q, u32 qlen) {
    u32 q0 = (u8)q[0];
    u32 sub = 0u;
    for (u32 i = 0u; i < len; ++i) {
        u32 u = (u32)s[i];
        if ((u & 0xFF80u) != 0u) return search_match_utf16_slow(s, len, q, qlen);
        if (u == 0u) return sub;
        if (search_fold_ascii_char((u8)u) == q0) {
            u32 non_ascii = 0u;
            if (qlen == 1u || search_ascii_probe(s, len, i, q, qlen, &non_ascii)) {
                if (i == 0u || search_is_sep(search_fold_ascii_char((u8)s[i - 1u])))
                    return SRCH_TIER_PREFIX;
                sub = SRCH_TIER_SUBSTRING;
            } else if (non_ascii) {
                return search_match_utf16_slow(s, len, q, qlen);
            }
        }
    }
    return sub;
}

__attribute__((always_inline)) static inline u32 search_match_utf16(
    const u16 *s,
    u32 len,
    const char *q,
    u32 qlen
) {
    if (!s || len == 0u || qlen == 0u) return 0u;
    u32 q0 = (u8)q[0];
    if (q0 >= 'a' && q0 <= 'z' && !search_ascii_reject_u16(s, len, q0))
        return 0u;
    return search_match_ascii_full(s, len, q, qlen);
}

__attribute__((noinline)) u32 search_utf16_to_safe_utf8(const u16 *s, u32 len, char *out, u32 cap) {
    if (!out || cap == 0u) return 0u;
    out[0] = '\0';
    if (!s || len == 0u || cap == 1u) return 0u;

    u32 pos = 0u;
    u32 i = 0u;
    while (i < len) {
        u32 u = (u32)s[i++];
        if (u == 0u) break;

        if (u >= 0xD800u && u <= 0xDBFFu) {
            if (i < len && s[i] >= 0xDC00u && s[i] <= 0xDFFFu) i++;
            continue;
        }
        if (u >= 0xDC00u && u <= 0xDFFFu) continue;
        if ((u >= 0x0300u && u <= 0x036Fu) || u == 0x00ADu ||
            (u >= 0x200Bu && u <= 0x200Fu) || u == 0xFEFFu)
            continue;

        while (i < len && s[i] >= 0x0300u && s[i] <= 0x036Fu) {
            u32 mark = (u32)s[i++];
            if (u < 0x80u && mark <= 0x0327u) {
                for (u32 r = 0u; r < (sizeof(k_nfc_rules) / sizeof(k_nfc_rules[0])); ++r) {
                    if (k_nfc_rules[r].base == (u8)u &&
                        (u32)k_nfc_rules[r].mark == (mark - 0x0300u)) {
                        u = (u32)k_nfc_rules[r].nfc;
                        break;
                    }
                }
            }
        }

        if (u < 0x0020u) {
            u = ' ';
        } else if (u == 0x00A0u || (u >= 0x2000u && u <= 0x200Au) || u == 0x202Fu) {
            u = ' ';
        } else if (u >= 0x2010u && u <= 0x2015u) {
            u = '-';
        } else if ((u >= 0x2018u && u <= 0x201Bu) || u == 0x02BCu) {
            u = '\'';
        } else if (u >= 0x201Cu && u <= 0x201Fu) {
            u = '"';
        } else if (u == 0x2026u) {
            u = '.';
        }

        if (u < 0x0080u) {
            if (pos + 1u >= cap) break;
            out[pos++] = (char)u;
        } else if (u < 0x0800u) {
            if (pos + 2u >= cap) break;
            out[pos++] = (char)(0xC0u | (u >> 6));
            out[pos++] = (char)(0x80u | (u & 0x3Fu));
        } else {
            if (pos + 3u >= cap) break;
            out[pos++] = (char)(0xE0u | (u >> 12));
            out[pos++] = (char)(0x80u | ((u >> 6) & 0x3Fu));
            out[pos++] = (char)(0x80u | (u & 0x3Fu));
        }
    }
    out[pos] = '\0';
    return pos;
}

typedef struct {
    const u32 *desc;
    const u8  *pool;
    u32        cnt;
    u8        *st;
} StrcFast;

static void search_open_strc(u8 *db, u32 off, StrcFast *out) {
    u8 *st = db + off;
    out->st = st;
    out->desc = (const u32 *)0;
    out->pool = (const u8 *)0;
    out->cnt = 0u;
    if (WORD(st, 0x00u) == SRCH_STRC_MAGIC && WORD(st, 0x24u) != 0u) {
        u32 desc_h = WORD(st, 0x08u);
        u32 pool_h = WORD(st, 0x10u);
        if (desc_h != 0u && pool_h != 0u) {
            out->desc = *(const u32 *const *)desc_h;
            out->pool = *(const u8 *const *)pool_h;
            out->cnt = WORD(st, 0x14u);
        }
    }
}

__attribute__((noinline)) static void search_fetch_strc_slow(
    const StrcFast *sf,
    u32 id,
    const u16 **out_p,
    u32 *out_chars
) {
    u16 *p = (u16 *)0;
    u32 bytes = 0u;
    if (id != 0u && CALL(FW_A_00073028, int (*)(u8 *, u32, u16 **, u32 *))(sf->st, id, &p, &bytes) != 0 && p) {
        *out_p = p;
        *out_chars = bytes >> 1;
        return;
    }
    *out_p = (const u16 *)0;
    *out_chars = 0u;
}

__attribute__((always_inline)) static inline void search_fetch_strc(
    const StrcFast *sf,
    u32 id,
    const u16 **out_p,
    u32 *out_chars
) {
    if (sf->desc && id != 0u && id <= sf->cnt) {
        const u32 *d = &sf->desc[(id - 1u) << 1];
        *out_p = (const u16 *)(const void *)(sf->pool + d[0]);
        *out_chars = d[1] >> 1;
        return;
    }
    search_fetch_strc_slow(sf, id, out_p, out_chars);
}

static void search_reset_query_filters(u8 *ui, u8 *query) {
    if (!ui || !query) return;
    for (u32 k = 0u; k < 5u; ++k) {
        WORD(query, 0x5Cu + k * 4u) = 0xFFFFFFFFu;
        HALF(query, 0x070u + k * 0x200u) = 0u;
    }
    WORD(query, 0xA74u) = 0u;
    WORD(query, 0xA78u) = 0u;
    BYTE(query, 0xAB4u) = 0u;
    BYTE(query, 0xAB5u) = 0u;
    for (u32 k = 0u; k < 5u; ++k) WORD(ui, 0x1500u + k * 4u) = 0xFFFFFFFFu;
    for (u32 k = 0u; k < 6u; ++k) WORD(ui, 0x1824u + k * 4u) = 0xFFFFFFFFu;
    BYTE(ui, 0x18A4u) = 0u;
    BYTE(ui, 0x18A5u) = 0u;
    (void)CALL(FW_A_000BFC14, int (*)(u8 *, int))(query, 0);
}

static int search_query_needs_reset(const u8 *ui, const u8 *query) {
    if (g_search.drilled_dirty != 0u) return 1;
    if (HALF(query, 0x070u) != 0u || HALF(query, 0x270u) != 0u ||
        HALF(query, 0x470u) != 0u || HALF(query, 0x670u) != 0u ||
        HALF(query, 0x870u) != 0u)
        return 1;
    if (BYTE(query, 0xAB5u) != 0u || SWORD(query, 0x40u) > 0 || BYTE(ui, 0x18A5u) != 0u)
        return 1;
    return 0;
}

static void search_ensure_master_arrays(u8 *ui, u8 *query) {
    if (!ui || !query) return;
    int need_reset = search_query_needs_reset(ui, query);
    if (need_reset)
        search_reset_query_filters(ui, query);
    if (need_reset || WORD(query, 0xA8Cu) == 0u)
        (void)CALL(FW_A_0006E454, u32 (*)(u8 *))(query);
    if (need_reset || WORD(query, 0xA9Cu) == 0u)
        (void)CALL(FW_A_0006E3D0, u32 (*)(u8 *))(query);
    if (need_reset || WORD(query, 0xAACu) == 0u)
        (void)CALL(FW_A_0006E7CC, u32 (*)(u8 *))(query);
    g_search.drilled_dirty = 0u;
}

#define SRCH_T1_LO_CAP (sizeof(g_search.row_utf8) >> 1)

typedef struct {
    srch_u16_alias *lo;
    u16 hi[SRCH_MAX_HITS - SRCH_T1_LO_CAP];
} SearchT1Buf;

static inline void search_t1_push(SearchT1Buf *tb, u32 *cnt, u16 val) {
    u32 idx = *cnt;
    if (idx < SRCH_MAX_HITS) {
        if (idx < SRCH_T1_LO_CAP)
            tb->lo[idx] = val;
        else
            tb->hi[idx - SRCH_T1_LO_CAP] = val;
        *cnt = idx + 1u;
    }
}

static inline u16 search_t1_get(const SearchT1Buf *tb, u32 idx) {
    return (idx < SRCH_T1_LO_CAP) ? tb->lo[idx] : tb->hi[idx - SRCH_T1_LO_CAP];
}

static void search_flush_t1_hits(u32 cat_type, u32 t1_cnt, const SearchT1Buf *t1_buf) {
    for (u32 k = 0u; k < t1_cnt && g_search.hit_count < SRCH_MAX_HITS; ++k) {
        u32 p = g_search.hit_count++;
        g_search.hits[p].type = (u8)cat_type;
        g_search.hits[p].tier = SRCH_TIER_SUBSTRING;
        g_search.hits[p].idx = search_t1_get(t1_buf, k);
    }
}

__attribute__((noinline)) static void search_scan_id_category(
    u32 cat_type,
    const u32 *ids,
    u32 id_cnt,
    const StrcFast *sf,
    SearchT1Buf *t1_buf
) {
    if (!ids || id_cnt == 0u || g_search.hit_count >= SRCH_MAX_HITS) return;
    u32 t1_cnt = 0u;
    const char *q = g_search.query;
    u32 qlen = g_search.qlen;

    for (u32 i = 0u; i < id_cnt; ++i) {
        const u16 *p = (const u16 *)0;
        u32 len = 0u;
        search_fetch_strc(sf, ids[i], &p, &len);
        u32 tier = search_match_utf16(p, len, q, qlen);
        if (tier == SRCH_TIER_PREFIX) {
            u32 hpos = g_search.hit_count++;
            g_search.hits[hpos].type = (u8)cat_type;
            g_search.hits[hpos].tier = SRCH_TIER_PREFIX;
            g_search.hits[hpos].idx = (u16)i;
            if (g_search.hit_count >= SRCH_MAX_HITS) break;
        } else if (tier == SRCH_TIER_SUBSTRING && g_search.hit_count + t1_cnt < SRCH_MAX_HITS) {
            search_t1_push(t1_buf, &t1_cnt, (u16)i);
        }
    }
    search_flush_t1_hits(cat_type, t1_cnt, t1_buf);
}

typedef struct {
    u32 t1_cnt;
    u32 cand_total;
    u32 examined_all;
} SongScanAcc;

__attribute__((noinline)) static int search_song_on_candidate(
    u32 idx,
    u32 tier,
    SongScanAcc *acc,
    SearchT1Buf *t1_buf
) {
    u32 cand_total = acc->cand_total;
    if (cand_total < SRCH_MAX_CAND)
        g_search.song_cand[cand_total] = (u16)idx;
    cand_total++;
    acc->cand_total = cand_total;

    if (tier == SRCH_TIER_PREFIX) {
        if (g_search.hit_count < SRCH_MAX_HITS) {
            u32 hpos = g_search.hit_count++;
            g_search.hits[hpos].type = SRCH_HIT_SONG;
            g_search.hits[hpos].tier = SRCH_TIER_PREFIX;
            g_search.hits[hpos].idx = (u16)idx;
        }
    } else if (g_search.hit_count + acc->t1_cnt < SRCH_MAX_HITS) {
        search_t1_push(t1_buf, &acc->t1_cnt, (u16)idx);
    }

    if (g_search.hit_count >= SRCH_MAX_HITS && cand_total > SRCH_MAX_CAND) {
        acc->examined_all = 0u;
        return 1;
    }
    return 0;
}

__attribute__((noinline)) static void search_scan_songs_fast_ascii(
    u8 *const *song_items,
    u32 song_cnt,
    const StrcFast *sf,
    SongScanAcc *acc,
    SearchT1Buf *t1_buf
) {
    u8 *const *cur = song_items;
    u8 *const *end = song_items + song_cnt;
    const u32 *desc = sf->desc;
    const u8 *pool = sf->pool;
    u32 sf_cnt = sf->cnt;
    u32 q0 = (u32)(u8)g_search.query[0];

    while (cur < end) {
        u8 *item = *cur++;
        if (!item || (BYTE(item, 0x1Du) & 1u) != 0u) continue;
        u8 *trk = (u8 *)WORD(item, 0x20u);
        if (!trk) continue;
        u32 tid = WORD(trk, 0x24u);
        const u16 *p;
        u32 len;
        if (__builtin_expect(tid != 0u && tid <= sf_cnt, 1)) {
            const u32 *d = &desc[(tid - 1u) << 1];
            p = (const u16 *)(const void *)(pool + d[0]);
            len = d[1] >> 1;
        } else {
            p = (const u16 *)0;
            len = 0u;
            search_fetch_strc_slow(sf, tid, &p, &len);
        }
        if (__builtin_expect(search_ascii_reject_u16(p, len, q0) != 0u, 0)) {
            u32 tier = search_match_utf16(p, len, g_search.query, g_search.qlen);
            if (tier != 0u) {
                u32 idx = (u32)((cur - 1) - song_items);
                if (search_song_on_candidate(idx, tier, acc, t1_buf) != 0)
                    break;
            }
        }
    }
}

__attribute__((noinline)) static void search_scan_songs(
    u8 *const *song_items,
    u32 song_cnt,
    const StrcFast *sf,
    SearchT1Buf *t1_buf
) {
    if (!song_items || song_cnt == 0u) {
        g_search.narrow_valid = 1u;
        g_search.song_cand_cnt = 0u;
        g_search.narrow_len = g_search.qlen;
        for (u32 k = 0u; k <= g_search.qlen; ++k) g_search.narrow_q[k] = g_search.query[k];
        return;
    }

    int use_narrow = 0;
    if (g_search.narrow_valid != 0u && g_search.narrow_len > 0u && g_search.qlen >= g_search.narrow_len) {
        use_narrow = 1;
        for (u32 k = 0u; k < g_search.narrow_len; ++k) {
            if (g_search.query[k] != g_search.narrow_q[k]) {
                use_narrow = 0;
                break;
            }
        }
    }

    SongScanAcc acc;
    acc.t1_cnt = 0u;
    acc.cand_total = 0u;
    acc.examined_all = 1u;

    if (!use_narrow && sf->desc && g_search.qlen > 0u &&
        (u8)g_search.query[0] >= (u8)'a' && (u8)g_search.query[0] <= (u8)'z') {
        search_scan_songs_fast_ascii(song_items, song_cnt, sf, &acc, t1_buf);
    } else {
        const char *q = g_search.query;
        u32 qlen = g_search.qlen;
        u32 loop_cnt = use_narrow ? (u32)g_search.song_cand_cnt : song_cnt;
        const u32 *desc = sf->desc;
        const u8 *pool = sf->pool;
        u32 sf_cnt = sf->cnt;

        for (u32 n = 0u; n < loop_cnt; ++n) {
            u32 idx = use_narrow ? (u32)g_search.song_cand[n] : n;
            if (idx >= song_cnt) continue;
            u8 *item = song_items[idx];
            if (!item || (BYTE(item, 0x1Du) & 1u) != 0u) continue;
            u8 *trk = (u8 *)WORD(item, 0x20u);
            if (!trk) continue;
            u32 tid = WORD(trk, 0x24u);
            const u16 *p = (const u16 *)0;
            u32 len = 0u;
            if (desc && tid != 0u && tid <= sf_cnt) {
                const u32 *d = &desc[(tid - 1u) << 1];
                p = (const u16 *)(const void *)(pool + d[0]);
                len = d[1] >> 1;
            } else {
                search_fetch_strc_slow(sf, tid, &p, &len);
            }
            u32 tier = search_match_utf16(p, len, q, qlen);
            if (tier == 0u) continue;
            if (search_song_on_candidate(idx, tier, &acc, t1_buf) != 0) break;
        }
    }

    u32 t1_cnt = acc.t1_cnt;
    u32 cand_total = acc.cand_total;
    u32 examined_all = acc.examined_all;
    search_flush_t1_hits(SRCH_HIT_SONG, t1_cnt, t1_buf);

    /* Mandatory Correction #2: latch narrow_valid strictly when ALL items examined and <= 256 hits. */
    if (examined_all != 0u && cand_total <= SRCH_MAX_CAND) {
        g_search.narrow_valid = 1u;
        g_search.song_cand_cnt = (u16)cand_total;
        g_search.narrow_len = g_search.qlen;
        for (u32 k = 0u; k <= g_search.qlen; ++k) g_search.narrow_q[k] = g_search.query[k];
    } else {
        g_search.narrow_valid = 0u;
        g_search.song_cand_cnt = 0u;
        g_search.narrow_len = 0u;
    }
}

__attribute__((noinline)) void search_run_query(void) {
    u8 *ui = *(u8 *volatile *)FW_A_1041E7B4;
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *db = query ? (u8 *)WORD(query, 0xA70u) : (u8 *)0;

    search_reset_marquee();

    if (!db) {
        g_search.hit_count = 0u;
        g_search.res_sel = 0u;
        g_search.res_top = 0u;
        g_search.narrow_valid = 0u;
        return;
    }
    if (g_search.db_ptr != (u32)db) {
        g_search.db_ptr = (u32)db;
        g_search.narrow_valid = 0u;
        g_search.song_cand_cnt = 0u;
    }
    if (g_search.qlen == 0u) {
        g_search.hit_count = 0u;
        g_search.res_sel = 0u;
        g_search.res_top = 0u;
        g_search.narrow_valid = 0u;
        g_search.song_cand_cnt = 0u;
        return;
    }

    search_ensure_master_arrays(ui, query);
    CALL(FW_A_00093A78, void (*)(u8 *))(db);

    g_search.hit_count = 0u;
    SearchT1Buf t1_buf;
    t1_buf.lo = (srch_u16_alias *)(void *)g_search.row_utf8;
    StrcFast sf;

    if (g_search.hit_count < SRCH_MAX_HITS) {
        search_open_strc(db, 0x0DCu, &sf);
        search_scan_id_category(
            SRCH_HIT_ARTIST,
            (const u32 *)WORD(query, 0xA8Cu),
            WORD(query, 0xA90u),
            &sf,
            &t1_buf
        );
    }
    if (g_search.hit_count < SRCH_MAX_HITS) {
        search_open_strc(db, 0x134u, &sf);
        search_scan_id_category(
            SRCH_HIT_ALBUM,
            (const u32 *)WORD(query, 0xA9Cu),
            WORD(query, 0xAA0u),
            &sf,
            &t1_buf
        );
    }

    search_open_strc(db, 0x0B0u, &sf);
    search_scan_songs((u8 *const *)WORD(query, 0xAACu), WORD(query, 0xAB0u), &sf, &t1_buf);

    CALL(FW_A_000D8170, void (*)(u8 *))(db);

    if (g_search.hit_count == 0u) {
        g_search.res_sel = 0u;
        g_search.res_top = 0u;
    } else {
        if (g_search.res_sel >= g_search.hit_count)
            g_search.res_sel = (u8)(g_search.hit_count - 1u);
        if (g_search.res_top > g_search.res_sel)
            g_search.res_top = g_search.res_sel;
        if (g_search.hit_count <= 5u)
            g_search.res_top = 0u;
        else if (g_search.res_top > (u8)(g_search.hit_count - 5u))
            g_search.res_top = (u8)(g_search.hit_count - 5u);
    }
}

static void search_reset_listview(u32 view_id) {
    u8 *vm = CALL(FW_A_0006966C, u8 *(*)(void))();
    if (!vm) return;
    u8 *root = (u8 *)WORD(vm, 0x20u);
    if (!root) return;
    u32 root_vt = WORD(root, 0x00u);
    if (!root_vt) return;
    i32 find_off = SWORD((u8 *)root_vt, 0xCCu);
    u8 *view = CALL(root_vt + (u32)find_off, u8 *(*)(u8 *, u32))(root, view_id);
    if (!view) return;
    u32 view_vt = WORD(view, 0x00u);
    if (!view_vt) return;
    i32 foc_off = SWORD((u8 *)view_vt, 0xD0u);
    u8 *cur = CALL(view_vt + (u32)foc_off, u8 *(*)(u8 *, int, int))(view, 1, 1);
    u8 *lv = (u8 *)0;
    for (u32 hop = 0u; hop < 8u && cur; ++hop) {
        lv = CALL(FW_A_0005B224, u8 *(*)(u8 *, u32))(cur, 0x1700u);
        if (lv) break;
        u8 *cont = CALL(FW_A_0005B224, u8 *(*)(u8 *, u32))(cur, 0x1100u);
        if (!cont) break;
        u32 c_vt = WORD(cont, 0x00u);
        if (!c_vt) break;
        i32 child_off = SWORD((u8 *)c_vt, 0xE4u);
        cur = CALL(c_vt + (u32)child_off, u8 *(*)(u8 *, int, int))(cont, 1, 1);
    }
    if (!lv) return;
    i32 vmin = SWORD(lv, 0x9Cu);
    CALL(FW_A_000C9FB0, void (*)(u8 *, i32, int))(lv, vmin, 0);
    if ((WORD(lv, 0xB0u) & 1u) != 0u) {
        SWORD(lv, 0xA8u) = vmin;
        WORD(lv, 0xA4u) = 0u;
    } else {
        CALL(FW_A_000A5804, void (*)(u8 *, i32))(lv, vmin);
    }
    CALL(FW_A_0008C2DC, void (*)(u8 *))(lv);
}

static u32 search_drill_artist(u8 *ui, u32 idx) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    if (!query || idx >= WORD(query, 0xA90u)) return 0u;
    search_reset_query_filters(ui, query);
    CALL(FW_A_000DB440, void (*)(u8 *, int))(ui, 3);
    (void)CALL(FW_A_000BEAFC, int (*)(u8 *, int))(ui, (int)idx + 1);
    g_search.drilled_dirty = 1u;
    if (CALL(FW_A_0006E3D0, u32 (*)(u8 *))(query) > 0u) {
        CALL(FW_A_000D89D0, void (*)(u8 *))(ui);
        search_reset_listview(0x260Fu);
        return 1u;
    }
    BYTE(ui, 0x18A5u) = 9u;
    (void)CALL(FW_A_0006E7CC, u32 (*)(u8 *))(query);
    CALL(FW_A_000DB3D4, void (*)(u8 *))(ui);
    search_reset_listview(0x260Eu);
    return 5u;
}

static u32 search_drill_album(u8 *ui, u32 idx) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    if (!query || idx >= WORD(query, 0xAA0u)) return 0u;
    search_reset_query_filters(ui, query);
    CALL(FW_A_000DB440, void (*)(u8 *, int))(ui, 3);
    (void)CALL(FW_A_000BE920, int (*)(u8 *, int))(ui, (int)idx + 1);
    (void)CALL(FW_A_0006E7CC, u32 (*)(u8 *))(query);
    CALL(FW_A_000DB3D4, void (*)(u8 *))(ui);
    search_reset_listview(0x260Eu);
    g_search.drilled_dirty = 1u;
    return 2u;
}

static int search_is_aliased_playlist(const u8 *query, u32 ephem_ptr) {
    if (ephem_ptr == 0u) return 0;
    if (ephem_ptr == WORD(query, 0x48u) || ephem_ptr == WORD(query, 0x50u) ||
        ephem_ptr == WORD(query, 0x54u) || ephem_ptr == WORD(query, 0x58u))
        return 1;
    u32 pl_cnt = WORD(query, 0xA80u);
    const u32 *pl_arr = (const u32 *)WORD(query, 0xA7Cu);
    if (pl_arr) {
        for (u32 i = 0u; i < pl_cnt; ++i) {
            if (pl_arr[i] == ephem_ptr) return 1;
        }
    }
    return 0;
}

static u32 search_play_song_hits(u8 *ui, u32 sel_hit_pos) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *db = query ? (u8 *)WORD(query, 0xA70u) : (u8 *)0;
    if (!db) return 0u;

    CALL(FW_A_00093A78, void (*)(u8 *))(db);
    u32 song_cnt = WORD(query, 0xAB0u);
    u8 **song_items = (u8 **)WORD(query, 0xAACu);
    if (!song_items || sel_hit_pos >= g_search.hit_count ||
        g_search.hits[sel_hit_pos].idx >= song_cnt) {
        CALL(FW_A_000D8170, void (*)(u8 *))(db);
        return 0u;
    }

    u32 old_q = WORD(query, 0x44u);
    if (old_q != 0u) {
        if (search_is_aliased_playlist(query, old_q))
            WORD(query, 0x44u) = 0u;
        else
            CALL(FW_A_000514C8, void (*)(u8 *))(query);
    }

    u8 *new_q = (u8 *)0;
    CALL(FW_A_000985C0, void (*)(u8 *, u8 **))(query, &new_q);
    if (!new_q) {
        CALL(FW_A_000D8170, void (*)(u8 *))(db);
        return 0u;
    }

    u8 *app = (u8 *)WORD(query, 0x00u);
    if (!app) app = *(u8 *volatile *)FW_A_10419D18;
    u8 *audio = app ? (u8 *)WORD(app, 0x04u) : (u8 *)0;
    u32 shuf = (app && BYTE(app, 0x20u) != 0u) ? 1u : 0u;
    CALL(FW_A_000C4C20, void (*)(u8 *, u32))(new_q, shuf);

    u8 *target_cloned = (u8 *)0;
    for (u32 k = 0u; k < (u32)g_search.hit_count; ++k) {
        if (g_search.hits[k].type != SRCH_HIT_SONG) continue;
        u32 si = (u32)g_search.hits[k].idx;
        if (si >= song_cnt) continue;
        u8 *cloned = CALL(FW_A_00046FAC, u8 *(*)(u8 *, u8 *, int, u32))(
            song_items[si], new_q, 0, 0u);
        if (k == sel_hit_pos)
            target_cloned = cloned;
    }

    if (!target_cloned) {
        CALL(FW_A_000514F8, void (*)(u8 *, u32))(new_q, 0u);
        CALL(FW_A_000D8170, void (*)(u8 *))(db);
        return 0u;
    }

    if ((BYTE(new_q, 0xE4u) & 1u) != 0u) {
        CALL(FW_A_000C996C, void (*)(u8 *, u8 *, u32))(new_q, target_cloned, 0u);
        CALL(FW_A_00051AB8, void (*)(u8 *, u32))(new_q, 2u);
    }

    WORD(query, 0x44u) = (u32)new_q;
    CALL(FW_A_000D8170, void (*)(u8 *))(db);

    if (audio)
        (void)CALL(FW_A_000A2EC0, int (*)(u8 *, u8 *, u32))(audio, target_cloned, 1u);
    if (app)
        WORD(app, 0xB54u) = 0u;
#ifdef SEARCH_WITH_GAPLESS
    gapless_handoff_state[11] = 0u;
    gapless_handoff_state[12] = 0u;
    gapless_handoff_state[13] = 0u;
#endif
    if (audio)
        CALL(FW_A_000DA658, void (*)(u8 *))(audio);
    CALL(FW_A_000D9478, void (*)(u8 *))(ui);
    return 3u;
}

static inline char search_dock_char(u32 slot) {
    if (slot < 26u) return (char)('a' + slot);
    return (char)('0' + (slot - 26u));
}

static inline u32 search_slot_px_w(u32 slot) {
    if (slot == 12u || slot == 22u) return 13u; /* 'm', 'w' */
    if (slot < SRCH_SLOT_CLR) return 11u;
    if (slot == SRCH_SLOT_CLR)
        return 1u + (u32)(g_search.btn_w_clr ? g_search.btn_w_clr : 24u);
    return 1u + (u32)(g_search.btn_w_done ? g_search.btn_w_done : 35u);
}

static u32 search_slot_vx(u32 slot) {
    u32 vx = 2u; /* vx=0 left end-cap border, vx=1 inner 1px white pad */
    for (u32 k = 0u; k < slot; ++k)
        vx += search_slot_px_w(k);
    return vx;
}

static u32 search_total_ribbon_px(void) {
    return search_slot_vx(SRCH_SLOT_MAX + 1u) + 2u; /* +2: vx=total-2 white pad, vx=total-1 right end-cap */
}

static void search_sync_dock_scroll(void) {
    u32 sel = (u32)g_search.dock_sel;
    if (sel > SRCH_SLOT_MAX) sel = SRCH_SLOT_MAX;
    u32 total = search_total_ribbon_px();
    u32 max_scroll = (total > 132u) ? (total - 132u) : 0u;

    u32 keep_l = (sel == 0u) ? 0u : search_slot_vx(sel);
    u32 keep_r = (sel == SRCH_SLOT_DONE) ? total : (search_slot_vx(sel) + search_slot_px_w(sel));

    u32 sc = (u32)g_search.ribbon_scroll_px;
    if (sc > max_scroll) sc = max_scroll;
    if (keep_l < sc) sc = keep_l;
    if (keep_r > sc + 132u) sc = keep_r - 132u;
    if (sc > max_scroll) sc = max_scroll;
    g_search.ribbon_scroll_px = (u16)sc;
}

static u32 search_activate_hit(u8 *ui, u32 hit_pos) {
    if (hit_pos >= (u32)g_search.hit_count) return 0u;
    SearchHit h = g_search.hits[hit_pos];
    if (h.type == SRCH_HIT_ARTIST) return search_drill_artist(ui, (u32)h.idx);
    if (h.type == SRCH_HIT_ALBUM)  return search_drill_album(ui, (u32)h.idx);
    return search_play_song_hits(ui, hit_pos);
}

__attribute__((noinline)) static u32 search_vm_nav_action(u32 prop_id) {
    g_search.swallow_sel_up = 0u;
    if (prop_id == SRCH_ACT_MENU) {
        search_reset_marquee();
        if (g_search.mode == SRCH_MODE_RESULTS) {
            g_search.mode = SRCH_MODE_DOCK;
            g_search.wheel_acc = 0;
            search_invalidate();
            return 0u;
        }
        g_search.visible = 0u;
        g_search.wheel_acc = 0;
        return 1u;
    }

    if (prop_id == SRCH_ACT_NEXT) {
        if (g_search.mode == SRCH_MODE_DOCK) {
            if (g_search.qlen > 0u && g_search.qlen < SRCH_MAX_QUERY &&
                g_search.query[g_search.qlen - 1u] != ' ') {
                g_search.query[g_search.qlen++] = ' ';
                g_search.query[g_search.qlen] = '\0';
                search_run_query();
                search_invalidate();
            }
            return 0u;
        }
        return 1u;
    }

    if (prop_id == SRCH_ACT_PREV) {
        if (g_search.mode == SRCH_MODE_DOCK) {
            if (g_search.qlen > 0u) {
                g_search.query[--g_search.qlen] = '\0';
                search_run_query();
                search_invalidate();
            }
            return 0u;
        }
        return 1u;
    }

    return 0u;
}

__attribute__((noinline)) static u32 search_vm_select_action(u8 *ui, u8 *query, u32 prop_id) {
    if (prop_id == SRCH_ACT_HOLD_SELECT) {
        if (g_search.mode == SRCH_MODE_DOCK) {
            g_search.swallow_sel_up = 1u;
            if (g_search.hit_count > 0u) {
                g_search.mode = SRCH_MODE_RESULTS;
                g_search.res_sel = 0u;
                g_search.res_top = 0u;
                g_search.wheel_acc = 0;
                search_reset_marquee();
                search_invalidate();
            }
            return 0u;
        }
        if (g_search.hit_count == 0u || (u32)g_search.res_sel >= (u32)g_search.hit_count) {
            g_search.swallow_sel_up = 1u;
            return 0u;
        }
        SearchHit h = g_search.hits[g_search.res_sel];
        u32 ret = 0u;
        if (h.type == SRCH_HIT_ARTIST) {
            ret = search_drill_artist(ui, (u32)h.idx);
        } else {
#ifdef SEARCH_WITH_PLAY_NEXT
            if (ui && query) {
                search_ensure_master_arrays(ui, query);
                if (h.type == SRCH_HIT_SONG && (u32)h.idx < WORD(query, 0xAB0u)) {
                    int op = -16 - (int)((u32)h.idx << 2);
                    if (play_next_dispatch(ui, op))
                        ret = 4u;
                } else if (h.type == SRCH_HIT_ALBUM && (u32)h.idx < WORD(query, 0xAA0u)) {
                    int op = -16 - (int)((((u32)h.idx + 1u) << 2) | 3u);
                    g_search.drilled_dirty = 1u;
                    if (play_next_dispatch(ui, op))
                        ret = 4u;
                }
            }
#else
            (void)query;
            ret = search_activate_hit(ui, (u32)g_search.res_sel);
#endif
        }
        if (ret == 0u)
            g_search.swallow_sel_up = 1u;
        else
            search_reset_marquee();
        return ret;
    }

    if (g_search.swallow_sel_up != 0u) {
        g_search.swallow_sel_up = 0u;
        return 0u;
    }
    if (g_search.mode == SRCH_MODE_RESULTS) {
        search_reset_marquee();
        if (g_search.hit_count == 0u) {
            g_search.mode = SRCH_MODE_DOCK;
            g_search.wheel_acc = 0;
            search_invalidate();
            return 0u;
        }
        return search_activate_hit(ui, (u32)g_search.res_sel);
    }
    u32 sel = (u32)g_search.dock_sel;
    if (sel == SRCH_SLOT_DONE) {
        if (g_search.hit_count > 0u) {
            g_search.mode = SRCH_MODE_RESULTS;
            g_search.res_sel = 0u;
            g_search.res_top = 0u;
            g_search.wheel_acc = 0;
            search_reset_marquee();
            search_invalidate();
        }
        return 0u;
    }
    if (sel == SRCH_SLOT_CLR) {
        if (g_search.qlen > 0u) {
            g_search.qlen = 0u;
            g_search.query[0] = '\0';
            search_run_query();
            search_invalidate();
        }
        return 0u;
    }
    if (g_search.qlen < SRCH_MAX_QUERY) {
        g_search.query[g_search.qlen++] = search_dock_char(sel);
        g_search.query[g_search.qlen] = '\0';
        search_run_query();
        search_invalidate();
    }
    return 0u;
}

u32 search_vm_action(u32 prop_id) {
    u8 *ui = *(u8 *volatile *)FW_A_1041E7B4;
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;

    if (prop_id == SRCH_ACT_FRESH) {
        search_reset_marquee();
        g_search.mode = SRCH_MODE_DOCK;
        g_search.qlen = 0u;
        g_search.query[0] = '\0';
        g_search.narrow_valid = 0u;
        g_search.song_cand_cnt = 0u;
        g_search.narrow_len = 0u;
        g_search.hit_count = 0u;
        g_search.dock_sel = 0u;
        g_search.ribbon_scroll_px = 0u;
        g_search.res_sel = 0u;
        g_search.res_top = 0u;
        g_search.wheel_acc = 0;
        g_search.drilled_dirty = 1u;
        g_search.swallow_sel_up = 0u;
        return 0u;
    }

    if (prop_id == SRCH_ACT_ENTER) {
        g_search.visible = 1u;
        g_search.wheel_acc = 0;
        g_search.swallow_sel_up = 0u;
        search_reset_marquee();
        if (ui && query) {
            u8 *db = (u8 *)WORD(query, 0xA70u);
            if (db && g_search.db_ptr != (u32)db) {
                g_search.db_ptr = (u32)db;
                g_search.narrow_valid = 0u;
                g_search.song_cand_cnt = 0u;
            }
            search_ensure_master_arrays(ui, query);
            if (g_search.qlen > 0u && g_search.hit_count == 0u)
                search_run_query();
        }
        search_invalidate();
        return 0u;
    }

    if (prop_id == SRCH_ACT_LEAVE) {
        g_search.visible = 0u;
        g_search.wheel_acc = 0;
        g_search.swallow_sel_up = 0u;
        search_reset_marquee();
        return 0u;
    }

    if (prop_id == SRCH_ACT_IS_RESULTS) {
        return (g_search.mode == SRCH_MODE_RESULTS) ? 1u : 0u;
    }

    if (prop_id == SRCH_ACT_HOLD_SELECT || prop_id == SRCH_ACT_SELECT) {
        return search_vm_select_action(ui, query, prop_id);
    }

    return search_vm_nav_action(prop_id);
}

static int search_extract_wheel_delta(void *event, short *out_delta) {
    if (!event || !out_delta) return 0;
    *out_delta = CALL(FW_A_0008A5BC, short (*)(void *))(event);
    return (*out_delta != 0) ? 1 : 0;
}

static int search_wheel_step(i32 delta) {
    if (search_is_locked() || delta == 0) return 0;
    i32 unit = (delta > 0) ? 1 : -1;
    i32 acc = (i32)g_search.wheel_acc;
    if ((acc > 0 && unit < 0) || (acc < 0 && unit > 0))
        acc = 0;
    acc += unit;

    i32 steps = 0;
    while (acc >= SRCH_WHEEL_DETENT) {
        steps++;
        acc -= SRCH_WHEEL_DETENT;
    }
    while (acc <= -SRCH_WHEEL_DETENT) {
        steps--;
        acc += SRCH_WHEEL_DETENT;
    }
    g_search.wheel_acc = (s16)acc;
    if (steps == 0) return 0;

    int moved = 0;
    if (g_search.mode == SRCH_MODE_DOCK) {
        i32 nxt = (i32)g_search.dock_sel + steps;
        if (nxt < 0) nxt = 0;
        if (nxt > (i32)SRCH_SLOT_MAX) nxt = (i32)SRCH_SLOT_MAX;
        if (nxt != (i32)g_search.dock_sel) {
            g_search.dock_sel = (u8)nxt;
            if (nxt == 0)
                g_search.ribbon_scroll_px = 0u;
            else
                search_sync_dock_scroll();
            moved = 1;
        }
    } else if (g_search.hit_count > 0u) {
        i32 max_sel = (i32)g_search.hit_count - 1;
        i32 nxt = (i32)g_search.res_sel + steps;
        if (nxt < 0) nxt = 0;
        if (nxt > max_sel) nxt = max_sel;
        if (nxt != (i32)g_search.res_sel) {
            g_search.res_sel = (u8)nxt;
            if (nxt < (i32)g_search.res_top)
                g_search.res_top = (u8)nxt;
            else if (nxt >= (i32)g_search.res_top + 5)
                g_search.res_top = (u8)(nxt - 4);
            search_reset_marquee();
            moved = 1;
        }
    }

    if (moved)
        CALL(FW_UI_CLICKER_TICK, void (*)(u32))(1u);
    return moved;
}

int search_dispatch(u32 command, void *event) {
    if (command == SRCH_CMD_WHEEL) {
        short delta = 0;
        if (search_extract_wheel_delta(event, &delta) && search_wheel_step((i32)delta))
            search_invalidate();
        return 1;
    }
#ifdef SEARCH_NEXT_DISP_LYRICS
    return lyrics_dispatch(command, event);
#elif defined(SEARCH_NEXT_DISP_SCREEN_LOCK)
    return screen_lock_dispatch(command, event);
#elif defined(SEARCH_NEXT_DISP_STOPWATCH)
    return stopwatch_dispatch(command, event);
#elif defined(SEARCH_NEXT_DISP_POMODORO)
    return pomo_dispatch(command, event);
#else
    return CALL(FW_A_00097B98, int (*)(u32, void *))(command, event);
#endif
}

int search_ui_event(void *owner, void *event) {
    if (event && WORD(event, 4u) == SRCH_TIME_4CC &&
        PTR(event, 8u) == (void *)g_search.ui_timer) {
        g_search.timer_active = 0u;
        if (g_search.visible == 0u || g_search.mode != SRCH_MODE_RESULTS ||
            g_search.hit_count == 0u || g_search.marquee_max_px == 0u) {
            search_stop_timer();
            return 1;
        }
        u32 speed = search_text_speed_mode();
        if (speed >= 4u) {
            search_reset_marquee();
            search_invalidate_owner(owner ? owner : search_renderer());
            return 1;
        }
        void *dst = owner ? owner : search_renderer();
        if (search_is_locked()) {
            search_arm_timer_ms(dst, (u32)k_marq_cfg[speed][0]);
            return 1;
        }
        u32 next_ms;
        if (g_search.marquee_phase != 2u) {
            g_search.marquee_phase = 1u;
            u32 nx = (u32)g_search.marquee_px + (u32)k_marq_cfg[speed][1];
            if (nx >= (u32)g_search.marquee_max_px) {
                g_search.marquee_px = g_search.marquee_max_px;
                g_search.marquee_phase = 2u;
                next_ms = (u32)k_marq_cfg[speed][2] * 50u;
            } else {
                g_search.marquee_px = (u16)nx;
                next_ms = (u32)k_marq_cfg[speed][0];
            }
        } else {
            g_search.marquee_px = 0u;
            g_search.marquee_phase = 0u;
            next_ms = (u32)k_marq_cfg[speed][2] * 50u;
        }
        search_arm_timer_ms(dst, next_ms);
        search_invalidate_owner(dst);
        return 1;
    }
    if (g_search.visible != 0u && !search_is_locked() &&
        event && WORD(event, 4u) == SRCH_WHEEL_4CC) {
        short delta = 0;
        if (search_extract_wheel_delta(event, &delta) && search_wheel_step((i32)delta))
            search_invalidate_owner(owner ? owner : search_renderer());
        return 1;
    }
#ifdef SEARCH_NEXT_UI_LYRICS
    return lyrics_ui_event(owner, event);
#elif defined(SEARCH_NEXT_UI_SCREEN_LOCK)
    return screen_lock_ui_event(owner, event);
#elif defined(SEARCH_NEXT_UI_STOPWATCH)
    return stopwatch_ui_event(owner, event);
#elif defined(SEARCH_NEXT_UI_POMODORO)
    return pomo_ui_event(owner, event);
#elif defined(SEARCH_NEXT_UI_UP_NEXT)
    if (up_next_ui_event(owner, event)) return 1;
    return CALL(FW_A_0007C954, int (*)(void *, void *))(owner, event);
#else
    return CALL(FW_A_0007C954, int (*)(void *, void *))(owner, event);
#endif
}

void search_on_disk_mode(void) {
    search_reset_marquee();
    g_search.db_ptr = 0u;
    g_search.narrow_valid = 0u;
    g_search.song_cand_cnt = 0u;
    g_search.narrow_len = 0u;
    g_search.hit_count = 0u;
    g_search.res_sel = 0u;
    g_search.res_top = 0u;
    g_search.drilled_dirty = 1u;
}

static const char *search_loc_str(u32 id, const char *fallback) {
    const char *s = CALL(FW_A_0006F6A0, const char *(*)(u32, u32))(SRCH_STR_4CC, id);
    return (s && s[0]) ? s : fallback;
}

static void search_fill_box(void *ctx, i32 top, i32 left, i32 bottom, i32 right) {
    if (top >= bottom || left >= right) return;
    i32 rect[4] = {top, left, bottom, right};
    CALL(FW_A_0009F054, void (*)(void *, const i32 *))(ctx, rect);
}

static void search_save_clip(const void *ctx, i32 out_clip[4]) {
    out_clip[0] = SWORD(ctx, 0x34u);
    out_clip[1] = SWORD(ctx, 0x38u);
    out_clip[2] = SWORD(ctx, 0x3Cu);
    out_clip[3] = SWORD(ctx, 0x40u);
}

static void search_restore_clip(void *ctx, const i32 base_clip[4]) {
    void *surf = (void *)WORD(ctx, 0x1Cu);
    CALL(FW_A_000C3B40, void (*)(void *, void *, const i32 *))(ctx, surf, base_clip);
}

static void search_set_local_clip(void *ctx, const i32 base_clip[4],
                                  i32 top, i32 left, i32 bottom, i32 right) {
    i32 ox = SWORD(ctx, 0x2Cu);
    i32 oy = SWORD(ctx, 0x30u);
    i32 rect[4] = {oy + top, ox + left, oy + bottom, ox + right};
    if (rect[0] < base_clip[0]) rect[0] = base_clip[0];
    if (rect[1] < base_clip[1]) rect[1] = base_clip[1];
    if (rect[2] > base_clip[2]) rect[2] = base_clip[2];
    if (rect[3] > base_clip[3]) rect[3] = base_clip[3];
    if (rect[0] > rect[2]) rect[0] = rect[2];
    if (rect[1] > rect[3]) rect[1] = rect[3];
    void *surf = (void *)WORD(ctx, 0x1Cu);
    CALL(FW_A_000C3B40, void (*)(void *, void *, const i32 *))(ctx, surf, rect);
}

static void search_draw_str(void *ctx, i32 x, i32 baseline, i32 max_w, u32 align, const char *s, int inverted) {
    u32 black = SRCH_COL_BLACK;
    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
    CALL(FW_A_000C4AA8, void (*)(void *, i32))(ctx, inverted ? 3 : 1);
    CALL(FW_A_000978A0, void (*)(void *, i32, i32))(ctx, x, baseline);
    CALL(FW_A_00058C18, void (*)(void *, const char *, i32, u32))(ctx, s, max_w, align);
    CALL(FW_A_000C4AA8, void (*)(void *, i32))(ctx, 0);
}

static void search_load_hit_label(u32 hit_pos) {
    g_search.row_utf8[0] = '\0';
    if (hit_pos >= (u32)g_search.hit_count) return;
    u8 *ui = *(u8 *volatile *)FW_A_1041E7B4;
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *db = query ? (u8 *)WORD(query, 0xA70u) : (u8 *)0;
    if (!db) return;

    SearchHit h = g_search.hits[hit_pos];
    CALL(FW_A_00093A78, void (*)(u8 *))(db);

    StrcFast sf;
    const u16 *p = (const u16 *)0;
    u32 len = 0u;
    if (h.type == SRCH_HIT_ARTIST) {
        const u32 *ids = (const u32 *)WORD(query, 0xA8Cu);
        if (ids && (u32)h.idx < WORD(query, 0xA90u)) {
            search_open_strc(db, 0x0DCu, &sf);
            search_fetch_strc(&sf, ids[h.idx], &p, &len);
        }
    } else if (h.type == SRCH_HIT_ALBUM) {
        const u32 *ids = (const u32 *)WORD(query, 0xA9Cu);
        if (ids && (u32)h.idx < WORD(query, 0xAA0u)) {
            search_open_strc(db, 0x134u, &sf);
            search_fetch_strc(&sf, ids[h.idx], &p, &len);
        }
    } else {
        u8 *const *items = (u8 *const *)WORD(query, 0xAACu);
        if (items && (u32)h.idx < WORD(query, 0xAB0u)) {
            u8 *item = items[h.idx];
            u8 *trk = item ? (u8 *)WORD(item, 0x20u) : (u8 *)0;
            if (trk) {
                search_open_strc(db, 0x0B0u, &sf);
                search_fetch_strc(&sf, WORD(trk, 0x24u), &p, &len);
            }
        }
    }

    if (p && len > 0u)
        (void)search_utf16_to_safe_utf8(p, len, g_search.row_utf8, sizeof(g_search.row_utf8));
    CALL(FW_A_000D8170, void (*)(u8 *))(db);
}

static void search_draw_badge(void *ctx, i32 top, u8 hit_type, int inverted) {
    static const u8 k_badge_glyphs[3][7] = {
        {0x0Eu, 0x11u, 0x11u, 0x1Fu, 0x11u, 0x11u, 0x11u}, /* 'A' (18 px) */
        {0x18u, 0x18u, 0x18u, 0x18u, 0x18u, 0x18u, 0x1Fu}, /* 'L' (17 px) */
        {0x0Eu, 0x11u, 0x10u, 0x0Eu, 0x01u, 0x11u, 0x0Eu}, /* 'S' (15 px) */
    };
    u32 black = SRCH_COL_BLACK;
    u32 white = SRCH_COL_WHITE;
    u32 border = inverted ? white : black;
    u32 fill = inverted ? black : white;
    u32 gi = (hit_type == SRCH_HIT_ARTIST) ? 0u : ((hit_type == SRCH_HIT_ALBUM) ? 1u : 2u);

    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &border);
    search_fill_box(ctx, top, 3, top + 11, 14);
    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &fill);
    search_fill_box(ctx, top + 1, 4, top + 10, 13);

    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &border);
    for (i32 ry = 0; ry < 7; ++ry) {
        u32 bits = (u32)k_badge_glyphs[gi][ry];
        i32 rx = 0;
        while (rx < 5) {
            if ((bits & (1u << (4 - rx))) == 0u) {
                rx++;
                continue;
            }
            i32 r0 = rx;
            while (rx < 5 && (bits & (1u << (4 - rx))) != 0u)
                rx++;
            search_fill_box(ctx, top + 2 + ry, 6 + r0, top + 3 + ry, 6 + rx);
        }
    }
}

static void search_paint_dock(void *view, void *ctx) {
    u32 white  = SRCH_COL_WHITE;
    u32 ltgrey = SRCH_COL_LTGREY;
    u32 dkgrey = SRCH_COL_DKGREY;
    u32 black  = SRCH_COL_BLACK;
    u8 align = 0u;
    i32 base_clip[4];
    search_save_clip(ctx, base_clip);

    /* 1. Top 3 Preview Rows (local y = 1..45, 3 x 15 px) */
    if (g_search.qlen > 0u && g_search.hit_count == 0u) {
        const char *none = search_loc_str(SRCH_STR_NOMATCH, "No Matches");
        CALL(FW_A_000C3DAC, void (*)(void *, const void *, void *, void *))(view, k_style_espy10b, ctx, &align);
        i32 nw = CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, none);
        i32 nx = (138 - nw) >> 1;
        if (nx < 4) nx = 4;
        search_draw_str(ctx, nx, 27, 134 - nx, (u32)align, none, 0);
    } else {
        u32 show = (g_search.hit_count < 3u) ? (u32)g_search.hit_count : 3u;
        for (u32 k = 0u; k < show; ++k) {
            i32 rtop = 1 + (i32)(k * 15u);
            u8 htype = g_search.hits[k].type;
            search_draw_badge(ctx, rtop + 2, htype, 0);
            search_load_hit_label(k);
            CALL(FW_A_000C3DAC, void (*)(void *, const void *, void *, void *))(view, k_style_espy10, ctx, &align);
            i32 max_w = (htype != SRCH_HIT_SONG) ? 109 : 117;
            search_draw_str(ctx, 17, rtop + 11, max_w, (u32)align, g_search.row_utf8, 0);
            if (htype != SRCH_HIT_SONG) {
                CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
                for (i32 d = 0; d < 5; ++d) {
                    search_fill_box(ctx, rtop + 3 + d, 129 + d, rtop + 4 + d, 130 + d);
                    if (d < 4)
                        search_fill_box(ctx, rtop + 11 - d, 129 + d, rtop + 12 - d, 130 + d);
                }
            }
        }
    }

    /* 2. 2px White Gap (y = 46..47) + Framed White Query Input Box (local y = 48..65, 132x18 at x = 3..134) */
    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
    search_fill_box(ctx, 48, 3, 66, 135);
    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &white);
    search_fill_box(ctx, 49, 4, 65, 134);

    CALL(FW_A_000C3DAC, void (*)(void *, const void *, void *, void *))(view, k_style_espy10b, ctx, &align);
    const char *qp = g_search.query;
    while (*qp != '\0' && CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, qp) > 122)
        qp++;
    i32 qw = 0;
    if (*qp != '\0') {
        qw = CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, qp);
        search_draw_str(ctx, 7, 60, 124, (u32)align, qp, 0);
    }
    i32 cx = (qw > 0) ? (7 + qw + 1) : 7;
    if (cx > 132) cx = 132;
    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
    search_fill_box(ctx, 51, cx, 63, cx + 1);

    /* 3. 2px White Gap (y = 66..67) + Outlined Character Ribbon (local y = 68..88, 132x21 at x = 3..134) */
    const char *clr_lbl = search_loc_str(SRCH_STR_CLR, "clr");
    const char *done_lbl = search_loc_str(SRCH_STR_DONE, "Done");
    i32 cw = CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, clr_lbl) + 6;
    i32 dw = CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, done_lbl) + 6;
    if (cw < 24) cw = 24;
    if (cw > 60) cw = 60;
    if (dw < 24) dw = 24;
    if (dw > 60) dw = 60;
    g_search.btn_w_clr = (u8)cw;
    g_search.btn_w_done = (u8)dw;
    search_sync_dock_scroll();

    i32 sc = (i32)g_search.ribbon_scroll_px;
    u32 total_px = search_total_ribbon_px();

    search_set_local_clip(ctx, base_clip, 68, 3, 89, 135);
    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &dkgrey);
    search_fill_box(ctx, 68, 3, 69, 135);
    search_fill_box(ctx, 88, 3, 89, 135);

    i32 lx = 3 - sc;
    if (lx + 1 > 3 && lx < 135)
        search_fill_box(ctx, 68, lx, 89, lx + 1);

    i32 vx = 2;
    char ch_buf[2];
    ch_buf[1] = '\0';

    for (u32 s = 0u; s <= SRCH_SLOT_MAX; ++s) {
        i32 sw = (i32)search_slot_px_w(s);
        i32 sx = 3 + vx - sc;
        vx += sw;
        if (sx >= 135) break;
        if (sx + sw <= 3) continue;

        int active = (s == (u32)g_search.dock_sel) ? 1 : 0;
        if (s < SRCH_SLOT_CLR) {
            ch_buf[0] = search_dock_char(s);
            if (active) {
                CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
                search_fill_box(ctx, 69, sx, 88, sx + sw);
            } else {
                CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &ltgrey);
                search_fill_box(ctx, 70, sx, 87, sx + sw);
            }
            i32 lw = CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, ch_buf);
            i32 tx = sx + ((sw - lw) >> 1);
            search_draw_str(ctx, tx, 82, 24, (u32)align, ch_buf, active);
        } else {
            i32 bx = sx + 1;
            i32 bw = sw - 1;
            const char *lbl = (s == SRCH_SLOT_CLR) ? clr_lbl : done_lbl;
            if (active) {
                CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
                search_fill_box(ctx, 70, bx, 87, bx + bw);
            } else {
                CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &dkgrey);
                search_fill_box(ctx, 70, bx, 71, bx + bw);
                search_fill_box(ctx, 86, bx, 87, bx + bw);
                search_fill_box(ctx, 71, bx, 86, bx + 1);
                search_fill_box(ctx, 71, bx + bw - 1, 86, bx + bw);
            }
            i32 lw = CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, lbl);
            i32 tx = bx + ((bw - lw) >> 1);
            search_draw_str(ctx, tx, 82, bw + 4, (u32)align, lbl, active);
        }
    }

    i32 rx = 3 + (i32)(total_px - 1u) - sc;
    if (rx + 1 > 3 && rx < 135) {
        CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &dkgrey);
        search_fill_box(ctx, 68, rx, 89, rx + 1);
    }
    search_restore_clip(ctx, base_clip);
}

static void search_paint_results(void *view, void *ctx) {
    u32 white = SRCH_COL_WHITE;
    u32 black = SRCH_COL_BLACK;
    u8 align = 0u;
    i32 base_clip[4];
    search_save_clip(ctx, base_clip);

    u32 total = (u32)g_search.hit_count;
    i32 bar_r = (total > 5u) ? 128 : 138;
    u32 speed = search_text_speed_mode();
    int any_marquee = 0;

    for (u32 vis = 0u; vis < 5u; ++vis) {
        u32 r = (u32)g_search.res_top + vis;
        if (r >= total) break;
        i32 rtop = (i32)(vis * 18u);
        int active = (r == (u32)g_search.res_sel) ? 1 : 0;
        if (active) {
            CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
            search_fill_box(ctx, rtop, 0, rtop + 18, bar_r);
        }

        u8 htype = g_search.hits[r].type;
        search_draw_badge(ctx, rtop + 3, htype, active);
        search_load_hit_label(r);

        CALL(FW_A_000C3DAC, void (*)(void *, const void *, void *, void *))(view, k_style_espy10b, ctx, &align);
        i32 avail_w = (htype != SRCH_HIT_SONG) ? (bar_r - 28) : (bar_r - 20);
        if (active && speed < 4u) {
            i32 sel_w = CALL(FW_A_000962A0, i32 (*)(void *, const char *))(ctx, g_search.row_utf8);
            if (sel_w > avail_w) {
                any_marquee = 1;
                u16 max_px = (u16)(sel_w - avail_w);
                g_search.marquee_max_px = max_px;
                if (g_search.marquee_px > max_px)
                    g_search.marquee_px = max_px;
                search_set_local_clip(ctx, base_clip, rtop, 17, rtop + 18, 17 + avail_w);
                search_draw_str(ctx, 17 - (i32)g_search.marquee_px, rtop + 13,
                                sel_w + 16, (u32)align, g_search.row_utf8, active);
                search_restore_clip(ctx, base_clip);
                if (g_search.timer_active == 0u && g_search.visible != 0u) {
                    u32 ms = (g_search.marquee_phase == 1u)
                        ? (u32)k_marq_cfg[speed][0]
                        : (u32)k_marq_cfg[speed][2] * 50u;
                    search_arm_timer_ms(search_renderer(), ms);
                }
            } else {
                search_draw_str(ctx, 17, rtop + 13, avail_w, (u32)align, g_search.row_utf8, active);
            }
        } else {
            search_draw_str(ctx, 17, rtop + 13, avail_w, (u32)align, g_search.row_utf8, active);
        }

        if (htype != SRCH_HIT_SONG) {
            u32 chev_col = active ? white : black;
            CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &chev_col);
            i32 cx = bar_r - 8;
            for (i32 d = 0; d < 5; ++d) {
                search_fill_box(ctx, rtop + 5 + d, cx + d, rtop + 6 + d, cx + d + 2);
                if (d < 4)
                    search_fill_box(ctx, rtop + 13 - d, cx + d, rtop + 14 - d, cx + d + 2);
            }
        }
    }

    if (!any_marquee)
        search_reset_marquee();

    /* Stock ScrollBar 0x1F00 (10px wide x=128..137, open top closed by y=18 hairline, 6px thumb x=130..135) */
    if (total > 5u) {
        u32 track_h = 88u;
        CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &black);
        search_fill_box(ctx, 0, 128, 91, 129);
        search_fill_box(ctx, 0, 137, 91, 138);
        search_fill_box(ctx, 90, 128, 91, 138);

        u32 thumb_h = search_udiv(5u * track_h, total);
        if (thumb_h < 8u) thumb_h = 8u;
        if (thumb_h > track_h) thumb_h = track_h;
        u32 max_top = total - 5u;
        u32 thumb_y = 1u + ((max_top > 0u) ? search_udiv((u32)g_search.res_top * (track_h - thumb_h), max_top) : 0u);
        search_fill_box(ctx, (i32)thumb_y, 130, (i32)(thumb_y + thumb_h), 136);
    }
}

void search_paint(void *view) {
    if (search_is_locked()) return;
    u32 white = SRCH_COL_WHITE;
    u32 ctx[17];

    CALL(FW_A_000EEF50, void *(*)(void *))(ctx);
    CALL(FW_A_00064644, void (*)(void *, void *))(view, ctx);
    CALL(FW_A_000C4AA8, void (*)(void *, i32))(ctx, 0);
    CALL(FW_A_000C3DA4, void (*)(void *, const void *))(ctx, &white);
    search_fill_box(ctx, 0, 0, 91, 138);

    if (g_search.mode == SRCH_MODE_RESULTS) {
        search_paint_results(view, ctx);
    } else {
        search_reset_marquee();
        search_paint_dock(view, ctx);
    }

    CALL(FW_A_000F98A4, void (*)(void *, u32))(ctx, 0u);
}
