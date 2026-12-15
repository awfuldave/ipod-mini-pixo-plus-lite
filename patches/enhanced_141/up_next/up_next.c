/* Live Playing Queue viewer, in-place track jump & safe queue editor for Mini 2G/1G 1.4.1.
 * Zero .data, 72-byte .bss (g_up_next), zero memcpy/memset/div/libgcc/BLX/Thumb.
 */

#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed int i32;

#define WORD(p, o)  (*(volatile u32 *)((u8 *)(p) + (o)))
#define SWORD(p, o) (*(volatile i32 *)((u8 *)(p) + (o)))
#define HALF(p, o)  (*(volatile u16 *)((u8 *)(p) + (o)))
#define BYTE(p, o)  (*(volatile u8 *)((u8 *)(p) + (o)))
#define CALL(a, t)  ((t)(a))

#define UN_PROP_LIST           0x000061F5u
#define UN_PROP_TITLE          0x000061F6u
#define UN_PROP_ICON           0x000061F7u
#define UN_PROP_SUBTITLE       0x000061FEu

#define UN_BMAP_PLAYING        0x00003337u
#define UN_BMAP_PAUSED         0x00003338u

#define TAG_VMIN               0x564D696Eu /* 'VMin' */
#define TAG_VMAX               0x564D6178u /* 'VMax' */
#define TAG_VVAL               0x5656616Cu /* 'VVal' */
#define TAG_STR                0x53747220u /* 'Str ' */
#define TAG_BMAP               0x424D6170u /* 'BMap' */
#define TAG_TIME               0x74696D65u /* 'time' */

#define UN_MAX_QUEUE           16384u
#define UN_MAX_OTG             1000u
#define UN_OP_SAVE_OTG         ((int)0xFB000001u)
#define UN_OP_LEAVE            ((int)0xFB000002u)
#define UN_SEL_CURRENT         0xFFFFFFFFu
#define UN_SEL_CLAMP           0xFFFFFFFEu
#define UN_DISP_UNSET          0xFFFFFFFFu
#define UN_TITLE_MAX_CHARS     120u

#define APP_SINGLETON_PTR      FW_A_10419D18
#define FW_MEDIA_UI_PTR        FW_A_1041E7B4
#define FW_EXIT_SCRUB          CALL(FW_A_0002DDB8, void (*)(u8 *))
#define FW_CLONE_ITEM          CALL(FW_A_00046FAC, u8 *(*)(u8 *, u8 *, void *, u32))
#define FW_REMOVE_ITEM         CALL(FW_A_0004F610, int (*)(u8 *))
#define FW_INVALIDATE_SLOT     CALL(FW_A_00051AB8, void (*)(u8 *, u32))
#define FW_DYNAMIC_CAST        CALL(FW_A_0005B224, u8 *(*)(u8 *, u32))
#define FW_OBJ_LOOKUP          CALL(FW_A_000623FC, void *(*)(u32))
#define FW_LOAD_BMAP           CALL(FW_A_000671F0, u32 (*)(u8 *, u32))
#define FW_PLAYBACK_STATE      CALL(FW_A_00069038, u32 (*)(u8 *))
#define FW_GET_VIEW_MGR        CALL(FW_A_0006966C, u8 *(*)(void))
#define FW_ITEM_AT             CALL(FW_A_0006B6C0, u8 *(*)(u8 *, u32, u32, u32))
#define FW_ITEM_INDEX          CALL(FW_A_0006EC8C, i32 (*)(u8 *, u32, u32))
#define FW_RES_GET             CALL(FW_A_0006F6A0, const char *(*)(u32, u32))
#define FW_GET_STR_BY_ID       CALL(FW_A_000731C0, int (*)(u8 *, u32, u16 *))
#define FW_TIMER_INIT          CALL(FW_A_00087184, void (*)(void *, void *, u32))
#define FW_LIST_INVALIDATE     CALL(FW_A_0008C2DC, void (*)(u8 *))
#define FW_LIST_GET_SELECTED   CALL(FW_A_00092018, i32 (*)(u8 *))
#define FW_LINK_ITEM           CALL(FW_A_00092730, int (*)(u8 *, u32 *, u32))
#define FW_DB_LOCK             CALL(FW_A_00093A78, void (*)(u8 *))
#define FW_AUDIO_TRACK_OFF     CALL(FW_A_000A235C, u32 (*)(u8 *))
#define FW_AUDIO_ACTIVE_TPLY   CALL(FW_A_000A2540, u8 *(*)(u8 *))
#define FW_PLAY_ITEM           CALL(FW_A_000A2EC0, int (*)(u8 *, u8 *, u32))
#define FW_PLAYLIST_CHANGED    CALL(FW_A_000A4768, void (*)(u8 *))
#define FW_LIST_REVEAL_TOP     CALL(FW_A_000A5804, void (*)(u8 *, i32))
#define FW_UTF16_TO_SCRATCH    CALL(FW_A_000C4E74, void (*)(u8 *, const u16 *))
#define FW_TIMER_SET_MS        CALL(FW_A_000C6DB4, void (*)(void *, u32))
#define FW_BUILD_SHUFFLE       CALL(FW_A_000C996C, int (*)(u8 *, u8 *, u32))
#define FW_LIST_SELECT_NOTIFY  CALL(FW_A_000C9FB0, void (*)(u8 *, i32, i32))
#define FW_TIMER_START         CALL(FW_A_000CBA30, void (*)(void *))
#define FW_TIMER_STOP          CALL(FW_A_000CC7F4, void (*)(void *))
#define FW_TPLY_ELAPSED_MS     CALL(FW_A_000D51C0, int (*)(u8 *, u32 *))
#define FW_UNLINK_ITEM         CALL(FW_A_000D7F60, int (*)(u8 *, u32))
#define FW_DB_UNLOCK           CALL(FW_A_000D8170, void (*)(u8 *))
#define FW_MUSIC_UI_REFRESH    CALL(FW_A_000D9478, void (*)(u8 *))

extern u8 *play_next_detach_otg_queue(u8 *query, u8 *audio, u8 *otg, u8 *cur_item, u8 **out_cur);

#ifdef UP_NEXT_WITH_GAPLESS
extern volatile u32 gapless_handoff_state[];
#endif

typedef struct {
    u32 pending_sel;                /* +0x00: UN_SEL_CURRENT, UN_SEL_CLAMP, or explicit target row */
    u32 staged_row;                 /* +0x04: row index staged at Hold-Center */
    const u8 *staged_item;          /* +0x08: PlaylistItem * identity staged at Hold-Center */
    u32 last_total;                 /* +0x0C: last queue count notified to ListView */
    u32 cached_upcoming_min_blocks; /* +0x10: folded 1000-min blocks of upcoming items */
    u32 cached_upcoming_ms_rem;     /* +0x14: remaining ms (< 60,000,000) of upcoming items */
    u16 cached_rem_count;           /* +0x18: remaining eligible track count (cur + upcoming) */
    u16 last_disp_cnt;              /* +0x1A: last displayed track count */
    u32 last_disp_min;              /* +0x1C: last displayed minute bucket key */
    u8 staged_valid;                /* +0x20: 1 when staged_item is valid */
    u8 cache_valid;                 /* +0x21: 1 when remaining cache is valid */
    u8 sub_slot;                    /* +0x22: active ping-pong subtitle slot (0 or 1) */
    u8 active_screen;               /* +0x23: 1 while Playing Queue (View 0x61F3) is open */
    char subtitle_buf[2][36];       /* +0x24..+0x6B: ping-pong subtitle buffers for TextView */
    u32 ui_timer[10];               /* +0x6C..+0x93: native 1000 ms Pixo UI Timer */
    u8 timer_ready;                 /* +0x94: 1 once ui_timer is initialized */
    u8 timer_armed;                 /* +0x95: 1 while ui_timer is armed */
    u8 pad2[2];                     /* +0x96..+0x97 */
} UpNextState;

_Static_assert(sizeof(UpNextState) == 152u, "UpNextState must be 152 bytes");

UpNextState g_up_next;

static u32 un_udiv(u32 num, u32 denom) {
    u32 q = 0u;
    u32 r = 0u;
    if (denom == 0u)
        return 0u;
    for (i32 bit = 31; bit >= 0; --bit) {
        r = (r << 1) | ((num >> (u32)bit) & 1u);
        if (r >= denom) {
            r -= denom;
            q |= (1u << (u32)bit);
        }
    }
    return q;
}

static void un_notify_prop(u8 *ui, u32 fourcc, u32 prop_id) {
    u32 vtbl = WORD(ui, 0x00u);
    u32 fn = vtbl + WORD(vtbl, 0x48u);
    CALL(fn, void (*)(u8 *, u32, u32))(ui, fourcc, prop_id);
}

static u8 *un_active_list_view(void) {
    u8 *vm = FW_GET_VIEW_MGR();
    if (!vm)
        return (u8 *)0;
    u8 *cur = (u8 *)WORD(vm, 0x24u);
    for (u32 hop = 0u; hop < 8u && cur; ++hop) {
        u8 *lv = FW_DYNAMIC_CAST(cur, 0x1700u);
        if (lv)
            return ((u32)HALF(lv, 0x1Cu) == UN_PROP_LIST) ? lv : (u8 *)0;
        u8 *cont = FW_DYNAMIC_CAST(cur, 0x1100u);
        if (!cont)
            break;
        u32 c_vt = WORD(cont, 0x00u);
        if (!c_vt)
            break;
        i32 child_off = SWORD((u8 *)c_vt, 0xE4u);
        cur = CALL(c_vt + (u32)child_off, u8 *(*)(u8 *, int, int))(cont, 1, 1);
    }
    return (u8 *)0;
}

static int un_resolve_queue(
    u8 *ui,
    u8 **out_query,
    u8 **out_app,
    u8 **out_audio,
    u8 **out_queue,
    u8 **out_q_root,
    u8 **out_cur_item
) {
    if (!ui)
        return 0;
    u8 *query = (u8 *)WORD(ui, 0x1Cu);
    if (!query)
        return 0;
    u8 *app = (u8 *)WORD(query, 0x00u);
    if (!app)
        return 0;
    u8 *audio = (u8 *)WORD(app, 0x04u);
    u8 *queue = (u8 *)WORD(query, 0x44u);
    if (!audio || !queue || WORD(audio, 0x2A4u) != (u32)queue)
        return 0;
    u8 *q_root = (u8 *)WORD(queue, 0x24u);
    u8 *cur_item = (u8 *)WORD(audio, 0x2A8u);
    if (!q_root || !cur_item || WORD(cur_item, 0x00u) != (u32)queue)
        return 0;
    u32 total = (u32)HALF(q_root, 0x2Eu);
    if (total == 0u || total > UN_MAX_QUEUE)
        return 0;

    if (out_query)
        *out_query = query;
    if (out_app)
        *out_app = app;
    if (out_audio)
        *out_audio = audio;
    if (out_queue)
        *out_queue = queue;
    if (out_q_root)
        *out_q_root = q_root;
    if (out_cur_item)
        *out_cur_item = cur_item;
    return 1;
}

static void un_sort_params(u8 *audio, u8 *queue, u32 *out_sort, u32 *out_rev) {
    if (BYTE(audio, 0x233u) != 0u) {
        *out_sort = 4u;
        *out_rev = 0u;
    } else {
        *out_sort = 39u;
        *out_rev = ((u32)BYTE(queue, 0xE5u) >> 1) & 1u;
    }
}

static void un_ensure_shuffle_ready_locked(u8 *audio, u8 *queue, u8 *cur_item) {
    if (BYTE(audio, 0x233u) != 0u)
        return;
    if ((BYTE(queue, 0xE4u) & 3u) == 1u) {
        FW_BUILD_SHUFFLE(queue, cur_item, 0u);
        FW_INVALIDATE_SLOT(queue, 2u);
    }
}

static u8 *un_item_at_locked(u8 *audio, u8 *queue, u32 idx) {
    u32 sort = 0u;
    u32 rev = 0u;
    un_sort_params(audio, queue, &sort, &rev);
    return FW_ITEM_AT(queue, sort, rev, idx);
}

static i32 un_item_rank_locked(u8 *audio, u8 *queue, u8 *item) {
    u32 sort = 0u;
    u32 rev = 0u;
    if (!item)
        return -1;
    un_sort_params(audio, queue, &sort, &rev);
    return FW_ITEM_INDEX(item, sort, rev);
}

static int un_item_is_playable(const u8 *it) {
    return (it && (BYTE(it, 0x1Du) & 1u) == 0u && WORD(it, 0x20u) != 0u) ? 1 : 0;
}

static int un_item_is_skipped_by_shuffle(
    const u8 *app,
    const u8 *audio,
    const u8 *queue,
    const u8 *cur_item,
    const u8 *it
) {
#ifdef UP_NEXT_WITH_SKIP_SHUFFLE
    if (!it || it == cur_item || !app || !audio || !queue)
        return 0;
    if ((BYTE(queue, 0xE4u) & 1u) == 0u || BYTE(app, 0x92u) != 0u || BYTE(audio, 0x233u) != 0u)
        return 0;
    if ((BYTE(it, 0x1Du) & 0x80u) != 0u)
        return 0;
    const u8 *trk = (const u8 *)WORD(it, 0x20u);
    if (trk && (BYTE(trk, 0xA6u) & 0x02u) != 0u)
        return 1;
#else
    (void)app;
    (void)audio;
    (void)queue;
    (void)cur_item;
    (void)it;
#endif
    return 0;
}

static u32 un_track_eff_ms(const u8 *trk) {
    if (!trk)
        return 0u;
    u32 raw = WORD(trk, 0x5Cu);
    u32 start = WORD(trk, 0x60u);
    u32 stop = WORD(trk, 0x64u);
    if (stop == 0u || stop > raw)
        stop = raw;
    return (start < stop) ? (stop - start) : raw;
}

static u32 un_cur_rem_ms(u8 *audio, const u8 *cur_item) {
    if (!audio || !un_item_is_playable(cur_item))
        return 0u;
    const u8 *trk = (const u8 *)WORD(cur_item, 0x20u);
    u32 eff = un_track_eff_ms(trk);
    u32 start = WORD(trk, 0x60u);
    u32 raw_pos = WORD(audio, 0x2778u);
    if (WORD(audio, 0x2768u) == 1u) {
        u8 *tp = FW_AUDIO_ACTIVE_TPLY(audio);
        u32 live_ms = 0u;
        if (tp && FW_TPLY_ELAPSED_MS(tp, &live_ms) == 0) {
            u32 off = FW_AUDIO_TRACK_OFF(audio);
            raw_pos = (live_ms > off) ? (live_ms - off) : 0u;
        }
    }
    u32 rel = (raw_pos > start) ? (raw_pos - start) : 0u;
    return (eff > rel) ? (eff - rel) : 0u;
}

static void un_fold_add_ms(u32 *min_blocks, u32 *ms_rem, u32 add_ms) {
    while (add_ms >= 60000000u) {
        add_ms -= 60000000u;
        *min_blocks += 1000u;
    }
    *ms_rem += add_ms;
    if (*ms_rem >= 60000000u) {
        *ms_rem -= 60000000u;
        *min_blocks += 1000u;
    }
}

static u32 un_ms_to_disp_key(u32 min_blocks, u32 ms) {
    if (min_blocks == 0u && ms == 0u)
        return 0u;
    if (min_blocks == 0u && ms < 60000u)
        return 1u;
    return 2u + min_blocks + un_udiv(ms, 60000u);
}

static void un_recompute_remaining_cache_locked(
    u8 *app,
    u8 *audio,
    u8 *queue,
    u8 *q_root,
    u8 *cur_item,
    i32 cur_idx
) {
    u32 total = (u32)HALF(q_root, 0x2Eu);
    u32 rem_count = un_item_is_playable(cur_item) ? 1u : 0u;
    u32 min_blocks = 0u;
    u32 ms_rem = 0u;

    if (cur_idx >= 0 && (u32)cur_idx + 1u < total) {
        u8 e4 = BYTE(queue, 0xE4u);
        u32 rev = ((u32)BYTE(queue, 0xE5u) >> 1) & 1u;
        u8 album_mode = BYTE(audio, 0x233u);
        u32 a8 = WORD(queue, 0xA8u);

        if ((e4 & 1u) == 0u && album_mode == 0u && a8 <= 1u) {
            u32 steps = 0u;
            u8 *it = (u8 *)WORD(cur_item, (rev == 0u) ? 0x08u : 0x0Cu);
            while (it && steps < total) {
                if (un_item_is_playable(it) &&
                    !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it)) {
                    ++rem_count;
                    un_fold_add_ms(&min_blocks, &ms_rem, un_track_eff_ms((const u8 *)WORD(it, 0x20u)));
                }
                it = (u8 *)WORD(it, (rev == 0u) ? 0x08u : 0x0Cu);
                ++steps;
            }
        } else if ((e4 & 3u) == 3u && album_mode == 0u && a8 <= 2u) {
            u32 cur_key = WORD(cur_item, 0x24u);
            u32 steps = 0u;
            for (u8 *it = (u8 *)WORD(q_root, 0x20u); it && steps < total; it = (u8 *)WORD(it, 0x08u), ++steps) {
                if (it == cur_item)
                    continue;
                u32 k = WORD(it, 0x24u);
                if ((rev == 0u && k > cur_key) || (rev != 0u && k < cur_key)) {
                    if (un_item_is_playable(it) &&
                        !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it)) {
                        ++rem_count;
                        un_fold_add_ms(&min_blocks, &ms_rem, un_track_eff_ms((const u8 *)WORD(it, 0x20u)));
                    }
                }
            }
        } else {
            for (u32 i = (u32)cur_idx + 1u; i < total; ++i) {
                u8 *it = un_item_at_locked(audio, queue, i);
                if (!it)
                    break;
                if (un_item_is_playable(it) &&
                    !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it)) {
                    ++rem_count;
                    un_fold_add_ms(&min_blocks, &ms_rem, un_track_eff_ms((const u8 *)WORD(it, 0x20u)));
                }
            }
        }
    }

    g_up_next.cached_upcoming_min_blocks = min_blocks;
    g_up_next.cached_upcoming_ms_rem = ms_rem;
    g_up_next.cached_rem_count = (u16)rem_count;
    g_up_next.cache_valid = 1u;
}

static u32 un_append_str(char *dst, u32 pos, u32 cap, const char *src) {
    if (!src)
        return pos;
    while (*src && pos + 1u < cap)
        dst[pos++] = *src++;
    return pos;
}

static u32 un_append_u32(char *dst, u32 pos, u32 cap, u32 val) {
    char rev[10];
    u32 n = 0u;
    do {
        u32 q = un_udiv(val, 10u);
        u32 d = val - q * 10u;
        rev[n++] = (char)('0' + d);
        val = q;
    } while (val != 0u && n < 10u);
    while (n > 0u && pos + 1u < cap)
        dst[pos++] = rev[--n];
    return pos;
}

static char *un_format_subtitle(u32 cnt, u32 disp_key) {
    char tmp[36];
    const u32 cap = (u32)sizeof(tmp);
    u32 pos = 0u;

    const char *suffix = FW_RES_GET(TAG_STR, UN_PROP_SUBTITLE);
    if (!suffix || !suffix[0])
        suffix = "left";

    pos = un_append_u32(tmp, pos, cap, cnt);
    if (pos + 1u < cap)
        tmp[pos++] = ' ';
    pos = un_append_str(tmp, pos, cap, suffix);
    pos = un_append_str(tmp, pos, cap, " \xC2\xB7 ");

    if (disp_key == 0u) {
        pos = un_append_str(tmp, pos, cap, "0m");
    } else if (disp_key == 1u) {
        pos = un_append_str(tmp, pos, cap, "< 1m");
    } else {
        u32 mins = disp_key - 2u;
        if (mins < 60u) {
            pos = un_append_u32(tmp, pos, cap, mins);
            if (pos + 1u < cap)
                tmp[pos++] = 'm';
        } else {
            u32 hrs = un_udiv(mins, 60u);
            u32 rem_mins = mins - hrs * 60u;
            pos = un_append_u32(tmp, pos, cap, hrs);
            pos = un_append_str(tmp, pos, cap, "h ");
            pos = un_append_u32(tmp, pos, cap, rem_mins);
            if (pos + 1u < cap)
                tmp[pos++] = 'm';
        }
    }
    tmp[pos] = '\0';

    u32 slot = (u32)(g_up_next.sub_slot & 1u);
    char *cur_buf = g_up_next.subtitle_buf[slot];
    int same = 1;
    for (u32 i = 0u; i < cap; ++i) {
        if (cur_buf[i] != tmp[i]) {
            same = 0;
            break;
        }
        if (tmp[i] == '\0')
            break;
    }
    if (same && cur_buf[0] != '\0')
        return cur_buf;

    if (cur_buf[0] != '\0') {
        slot ^= 1u;
        g_up_next.sub_slot = (u8)slot;
        cur_buf = g_up_next.subtitle_buf[slot];
    }
    for (u32 i = 0u; i <= pos; ++i)
        cur_buf[i] = tmp[i];
    return cur_buf;
}

static char *un_update_subtitle_from_cache(u8 *audio, const u8 *cur_item, u32 *out_cnt, u32 *out_disp_min) {
    u32 min_blocks = g_up_next.cached_upcoming_min_blocks;
    u32 ms = g_up_next.cached_upcoming_ms_rem;
    un_fold_add_ms(&min_blocks, &ms, un_cur_rem_ms(audio, cur_item));
    u32 cnt = (u32)g_up_next.cached_rem_count;
    u32 disp_min = un_ms_to_disp_key(min_blocks, ms);
    g_up_next.last_disp_cnt = (u16)cnt;
    g_up_next.last_disp_min = disp_min;
    char *ptr = un_format_subtitle(cnt, disp_min);
    if (out_cnt)
        *out_cnt = cnt;
    if (out_disp_min)
        *out_disp_min = disp_min;
    return ptr;
}

static void un_stop_timer(void) {
    if (g_up_next.timer_ready && g_up_next.timer_armed)
        FW_TIMER_STOP(g_up_next.ui_timer);
    g_up_next.timer_armed = 0u;
}

static void un_arm_timer(void) {
    void *owner = FW_OBJ_LOOKUP(0x2500u);
    if (!owner)
        return;
    if (!g_up_next.timer_ready || g_up_next.ui_timer[8] != (u32)owner) {
        if (g_up_next.timer_ready)
            FW_TIMER_STOP(g_up_next.ui_timer);
        FW_TIMER_INIT(owner, g_up_next.ui_timer, 0u);
        FW_TIMER_SET_MS(g_up_next.ui_timer, 1000u);
        g_up_next.timer_ready = 1u;
    }
    FW_TIMER_START(g_up_next.ui_timer);
    g_up_next.timer_armed = 1u;
}

void up_next_on_sleep(void) {
    g_up_next.active_screen = 0u;
    un_stop_timer();
    g_up_next.timer_ready = 0u;
}

static int un_compute_disp_key(u8 *ui, u32 *out_cnt, u32 *out_disp_min) {
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item))
        return 0;

    if (!g_up_next.cache_valid) {
        u8 *lock = (u8 *)WORD(query, 0xA70u);
        if (lock)
            FW_DB_LOCK(lock);
        i32 cur_idx = un_item_rank_locked(audio, queue, cur_item);
        if (cur_idx >= 0)
            un_recompute_remaining_cache_locked(app, audio, queue, q_root, cur_item, cur_idx);
        if (lock)
            FW_DB_UNLOCK(lock);
        if (!g_up_next.cache_valid)
            return 0;
    }

    u32 min_blocks = g_up_next.cached_upcoming_min_blocks;
    u32 ms = g_up_next.cached_upcoming_ms_rem;
    un_fold_add_ms(&min_blocks, &ms, un_cur_rem_ms(audio, cur_item));
    *out_cnt = (u32)g_up_next.cached_rem_count;
    *out_disp_min = un_ms_to_disp_key(min_blocks, ms);
    return 1;
}

static u32 un_queue_count(u8 *ui) {
    u8 *q_root = (u8 *)0;
    if (!un_resolve_queue(ui, 0, 0, 0, 0, &q_root, 0))
        return 0u;
    return (u32)HALF(q_root, 0x2Eu);
}

static void un_flush_gapless(u8 *app) {
    if (app)
        WORD(app, 0xB54u) = 0u;
#ifdef UP_NEXT_WITH_GAPLESS
    /* Clear PROSPECT (+44) before NEXT_ITEM (+48) and NEXT_ID (+52). */
    gapless_handoff_state[44u / 4u] = 0u;
    gapless_handoff_state[48u / 4u] = 0u;
    gapless_handoff_state[52u / 4u] = 0u;
#endif
}

static int un_queue_is_aliased(u8 *query, u8 *queue) {
    if (!query || !queue)
        return 0;
    if (WORD(query, 0x48u) == (u32)queue ||
        WORD(query, 0x50u) == (u32)queue ||
        WORD(query, 0x54u) == (u32)queue ||
        WORD(query, 0x58u) == (u32)queue)
        return 1;
    u32 pl_cnt = WORD(query, 0xA80u);
    u8 **pl_arr = (u8 **)WORD(query, 0xA7Cu);
    if (pl_arr && pl_cnt > 0u && pl_cnt <= 4096u) {
        for (u32 i = 0u; i < pl_cnt; ++i) {
            if (pl_arr[i] == queue)
                return 1;
        }
    }
    return 0;
}

static int un_detach_if_aliased_locked(
    u8 *query,
    u8 *audio,
    u8 **io_queue,
    u8 **io_q_root,
    u8 **io_cur_item
) {
    u8 *old_q = *io_queue;
    u8 *old_cur = *io_cur_item;
    if (!un_queue_is_aliased(query, old_q))
        return 1;

    u8 saved_e5_bits = (u8)(BYTE(old_q, 0xE5u) & 0x82u);
    u32 saved_a8 = WORD(old_q, 0xA8u);
    u8 *new_cur = (u8 *)0;
    u8 *new_q = play_next_detach_otg_queue(query, audio, old_q, old_cur, &new_cur);
    if (!new_q || !new_cur)
        return 0;

    BYTE(new_q, 0xE5u) = (u8)((BYTE(new_q, 0xE5u) & ~0x82u) | saved_e5_bits);
    WORD(new_q, 0xA8u) = saved_a8;
    u8 *new_root = (u8 *)WORD(new_q, 0x24u);
    if (!new_root)
        return 0;

    *io_queue = new_q;
    *io_q_root = new_root;
    *io_cur_item = new_cur;
    return 1;
}

static u8 *un_find_staged_item_locked(u8 *audio, u8 *queue, u8 *q_root) {
    if (!g_up_next.staged_valid || !g_up_next.staged_item)
        return (u8 *)0;

    u32 total = (u32)HALF(q_root, 0x2Eu);
    const u8 *staged = g_up_next.staged_item;
    if (g_up_next.staged_row < total) {
        u8 *fast = un_item_at_locked(audio, queue, g_up_next.staged_row);
        if (fast == staged)
            return fast;
    }

    u32 steps = 0u;
    for (u8 *it = (u8 *)WORD(q_root, 0x20u); it && steps < total; it = (u8 *)WORD(it, 0x08u), ++steps) {
        if (it == staged)
            return it;
    }
    return (u8 *)0;
}

static int un_normalize_queue_order_locked(u8 *audio, u8 *queue, u8 *q_root) {
    u32 total = (u32)HALF(q_root, 0x2Eu);
    u32 sort = 0u;
    u32 rev = 0u;
    u32 old_a8 = WORD(queue, 0xA8u);
    u8 album_mode = BYTE(audio, 0x233u);

    un_sort_params(audio, queue, &sort, &rev);
    if (album_mode == 0u && old_a8 <= 1u && rev == 0u)
        return 1;

    if (album_mode == 0u && old_a8 <= 1u && rev != 0u) {
        u8 *old_head = (u8 *)WORD(q_root, 0x20u);
        u8 *old_tail = (u8 *)WORD(q_root, 0x24u);
        u8 *it = old_head;
        u32 steps = 0u;
        while (it && steps < total) {
            u8 *next = (u8 *)WORD(it, 0x08u);
            u8 *prev = (u8 *)WORD(it, 0x0Cu);
            WORD(it, 0x08u) = (u32)prev;
            WORD(it, 0x0Cu) = (u32)next;
            it = next;
            ++steps;
        }
        WORD(q_root, 0x20u) = (u32)old_tail;
        WORD(q_root, 0x24u) = (u32)old_head;
        BYTE(queue, 0xE5u) = (u8)(BYTE(queue, 0xE5u) & ~2u);
        FW_INVALIDATE_SLOT(queue, 1u);
        return 1;
    }

    if (total == 0u || !un_item_at_locked(audio, queue, total - 1u))
        return 0;

    int desc = 0;
    if (album_mode == 0u && old_a8 == 2u) {
        desc = (rev != 0u);
    } else {
        for (u32 i = 0u; i < total; ++i) {
            u8 *it = un_item_at_locked(audio, queue, i);
            if (!it || WORD(it, 0x04u) != (u32)q_root)
                return 0;
            WORD(it, 0x24u) = i;
        }
    }

    u8 *head = (u8 *)WORD(q_root, 0x20u);
    for (u32 width = 1u; width < total; width <<= 1) {
        u8 *cur = head;
        u8 *new_head = (u8 *)0;
        u8 *new_tail = (u8 *)0;
        while (cur) {
            u8 *left = cur;
            u8 *l_tail = left;
            for (u32 k = 1u; k < width && l_tail; ++k)
                l_tail = (u8 *)WORD(l_tail, 0x08u);
            u8 *right = l_tail ? (u8 *)WORD(l_tail, 0x08u) : (u8 *)0;
            if (l_tail)
                WORD(l_tail, 0x08u) = 0u;
            u8 *r_tail = right;
            for (u32 k = 1u; k < width && r_tail; ++k)
                r_tail = (u8 *)WORD(r_tail, 0x08u);
            cur = r_tail ? (u8 *)WORD(r_tail, 0x08u) : (u8 *)0;
            if (r_tail)
                WORD(r_tail, 0x08u) = 0u;

            while (left && right) {
                u32 kl = WORD(left, 0x24u);
                u32 kr = WORD(right, 0x24u);
                int take_left = desc ? (kl >= kr) : (kl <= kr);
                u8 *pick = take_left ? left : right;
                if (take_left)
                    left = (u8 *)WORD(left, 0x08u);
                else
                    right = (u8 *)WORD(right, 0x08u);
                WORD(pick, 0x08u) = 0u;
                if (new_tail)
                    WORD(new_tail, 0x08u) = (u32)pick;
                else
                    new_head = pick;
                new_tail = pick;
            }
            u8 *rem = left ? left : right;
            if (rem) {
                if (new_tail)
                    WORD(new_tail, 0x08u) = (u32)rem;
                else
                    new_head = rem;
                while (WORD(rem, 0x08u) != 0u)
                    rem = (u8 *)WORD(rem, 0x08u);
                new_tail = rem;
            }
        }
        head = new_head;
    }

    u8 *prev = (u8 *)0;
    for (u8 *it = head; it; it = (u8 *)WORD(it, 0x08u)) {
        WORD(it, 0x0Cu) = (u32)prev;
        prev = it;
    }
    WORD(q_root, 0x20u) = (u32)head;
    WORD(q_root, 0x24u) = (u32)prev;

    BYTE(queue, 0xE4u) = (u8)(BYTE(queue, 0xE4u) & ~3u);
    FW_INVALIDATE_SLOT(queue, 2u);
    BYTE(audio, 0x233u) = 0u;
    WORD(audio, 0x29B4u) = WORD(audio, 0x29B4u) & ~0x300u;
    WORD(queue, 0xA8u) = 1u;
    BYTE(queue, 0xE5u) = (u8)(BYTE(queue, 0xE5u) & ~2u);
    FW_INVALIDATE_SLOT(queue, 1u);
    if (old_a8 > 1u && old_a8 < 39u)
        FW_INVALIDATE_SLOT(queue, old_a8);
    if (album_mode != 0u)
        FW_INVALIDATE_SLOT(queue, 4u);
    return 1;
}

static i32 un_read_top_row(u8 *lv) {
    i32 vmin = SWORD(lv, 0x9Cu);
    i32 top = vmin;
    if (WORD(lv, 0xB0u) & 1u) {
        top = SWORD(lv, 0xA8u);
    } else {
        u8 *vp = (u8 *)WORD(lv, 0x90u);
        i32 rh = vp ? (SWORD(vp, 0x60u) - SWORD(vp, 0x58u)) : 0;
        i32 diff = SWORD(lv, 0x78u) - SWORD(lv, 0x58u);
        if (rh > 0 && diff > 0)
            top = vmin + (i32)un_udiv((u32)diff, (u32)rh);
    }
    return top;
}

static void un_apply_list_viewport(u8 *lv, i32 sel, i32 top) {
    if (WORD(lv, 0xB0u) & 1u) {
        FW_LIST_SELECT_NOTIFY(lv, sel, 0);
        SWORD(lv, 0xA8u) = top;
        WORD(lv, 0xA4u) = 0u;
    } else {
        FW_LIST_SELECT_NOTIFY(lv, 0, 0);
        FW_LIST_REVEAL_TOP(lv, top);
        FW_LIST_SELECT_NOTIFY(lv, sel, 0);
    }
    FW_LIST_INVALIDATE(lv);
}

u32 up_next_get_prop(u8 *ui, u32 fourcc, u32 prop_id, u32 *out) {
    if (!out)
        return 0u;
    if (prop_id == UN_PROP_SUBTITLE) {
        if (fourcc != TAG_STR)
            return 0u;
        u32 cnt = 0u;
        u32 disp_min = 0u;
        if (!un_compute_disp_key(ui, &cnt, &disp_min)) {
            u32 slot = (u32)(g_up_next.sub_slot & 1u);
            g_up_next.subtitle_buf[slot][0] = '\0';
            *out = (u32)g_up_next.subtitle_buf[slot];
            return 0u;
        }
        g_up_next.last_disp_cnt = (u16)cnt;
        g_up_next.last_disp_min = disp_min;
        *out = (u32)un_format_subtitle(cnt, disp_min);
        return 1u;
    }
    if (prop_id != UN_PROP_LIST)
        return 0u;
    if (fourcc == TAG_VMIN || fourcc == TAG_VVAL) {
        *out = 0u;
        return 1u;
    }
    if (fourcc == TAG_VMAX) {
        *out = un_queue_count(ui);
        return 1u;
    }
    return 0u;
}

u32 up_next_get_indexed_prop(u8 *ui, u32 fourcc, u32 prop_id, u32 row_idx, u32 *out) {
    u8 *query = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;

    if (!out)
        return 0u;

    if (prop_id == UN_PROP_TITLE) {
        if (fourcc != TAG_STR)
            return 0u;
        if (!un_resolve_queue(ui, &query, 0, &audio, &queue, &q_root, &cur_item)) {
            BYTE(ui, 0x1520u) = 0u;
            *out = (u32)(ui + 0x1520u);
            return 0u;
        }
        u8 *lock = (u8 *)WORD(query, 0xA70u);
        u16 utf16_buf[260];
        utf16_buf[0] = 0u;
        if (lock)
            FW_DB_LOCK(lock);
        u32 total = (u32)HALF(q_root, 0x2Eu);
        int in_range = (row_idx < total);
        if (in_range) {
            u8 *item = un_item_at_locked(audio, queue, row_idx);
            u8 *track = item ? (u8 *)WORD(item, 0x20u) : (u8 *)0;
            if (track && lock)
                FW_GET_STR_BY_ID(lock + 0xB0u, WORD(track, 0x24u), utf16_buf);
        }
        if (lock)
            FW_DB_UNLOCK(lock);
        if (!in_range) {
            BYTE(ui, 0x1520u) = 0u;
            *out = (u32)(ui + 0x1520u);
            return 0u;
        }
        if (utf16_buf[0] > UN_TITLE_MAX_CHARS)
            utf16_buf[0] = UN_TITLE_MAX_CHARS;
        FW_UTF16_TO_SCRATCH(ui, utf16_buf);
        *out = (u32)(ui + 0x1520u);
        return 1u;
    }

    if (prop_id == UN_PROP_ICON) {
        if (fourcc != TAG_BMAP)
            return 0u;
        *out = 0u;
        if (!un_resolve_queue(ui, &query, 0, &audio, &queue, &q_root, &cur_item))
            return 0u;
        u8 *lock = (u8 *)WORD(query, 0xA70u);
        if (lock)
            FW_DB_LOCK(lock);
        u32 total = (u32)HALF(q_root, 0x2Eu);
        u8 *item = (row_idx < total) ? un_item_at_locked(audio, queue, row_idx) : (u8 *)0;
        int is_cur = (item != (u8 *)0 && item == cur_item);
        if (lock)
            FW_DB_UNLOCK(lock);
        if (is_cur) {
            u32 state = FW_PLAYBACK_STATE(query);
            u32 bmap_id = (state == 1u) ? UN_BMAP_PLAYING : ((state == 2u) ? UN_BMAP_PAUSED : 0u);
            if (bmap_id != 0u) {
                u8 *res_prov = (u8 *)WORD(ui, 0x10u);
                if (res_prov)
                    *out = FW_LOAD_BMAP(res_prov, bmap_id);
            }
        }
        return 1u;
    }

    return 0u;
}

void up_next_on_track_changed(u8 *ui) {
    u8 *lv = un_active_list_view();
    if (!lv) {
        un_stop_timer();
        return;
    }

    i32 orig_sel = FW_LIST_GET_SELECTED(lv);
    i32 orig_top = un_read_top_row(lv);
    i32 vis = SWORD(lv, 0xACu);
    if (vis <= 0)
        vis = 4;

    u32 total = 0u;
    int sub_ready = 0;
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item)) {
        u8 *lock = (u8 *)WORD(query, 0xA70u);
        if (lock)
            FW_DB_LOCK(lock);
        total = (u32)HALF(q_root, 0x2Eu);
        i32 cur_idx = un_item_rank_locked(audio, queue, cur_item);
        if (total > 0u && cur_idx >= 0 && (u32)cur_idx < total) {
            un_recompute_remaining_cache_locked(app, audio, queue, q_root, cur_item, cur_idx);
            sub_ready = 1;
        }
        if (lock)
            FW_DB_UNLOCK(lock);
        if (sub_ready)
            (void)un_update_subtitle_from_cache(audio, cur_item, 0, 0);
    }

    if (total != g_up_next.last_total) {
        g_up_next.last_total = total;
        un_notify_prop(ui, TAG_VMAX, UN_PROP_LIST);
    }
    un_notify_prop(ui, TAG_VVAL, UN_PROP_LIST);
    if (sub_ready)
        un_notify_prop(ui, TAG_STR, UN_PROP_SUBTITLE);

    if (total > 0u) {
        i32 sel = orig_sel;
        if (sel < 0)
            sel = 0;
        if ((u32)sel >= total)
            sel = (i32)(total - 1u);

        i32 max_top = ((i32)total > vis) ? ((i32)total - vis) : 0;
        i32 top = orig_top;
        if (top < 0)
            top = 0;
        if (top > max_top)
            top = max_top;
        if (sel < top)
            top = sel;
        else if (sel >= top + vis)
            top = sel - vis + 1;
        if (top < 0)
            top = 0;
        if (top > max_top)
            top = max_top;

        if (FW_LIST_GET_SELECTED(lv) != sel || un_read_top_row(lv) != top)
            un_apply_list_viewport(lv, sel, top);
        else
            FW_LIST_INVALIDATE(lv);
    } else {
        FW_LIST_INVALIDATE(lv);
    }

    if (audio && WORD(audio, 0x2768u) == 1u) {
        g_up_next.active_screen = 1u;
        un_arm_timer();
    } else {
        un_stop_timer();
    }
}

void up_next_on_progress_tick(u8 *ui) {
    if (!ui || !un_active_list_view())
        return;
    u32 cnt = 0u;
    u32 disp_min = 0u;
    if (!un_compute_disp_key(ui, &cnt, &disp_min))
        return;
    if (cnt == (u32)g_up_next.last_disp_cnt && disp_min == g_up_next.last_disp_min)
        return;
    g_up_next.last_disp_cnt = (u16)cnt;
    g_up_next.last_disp_min = disp_min;
    (void)un_format_subtitle(cnt, disp_min);
    un_notify_prop(ui, TAG_STR, UN_PROP_SUBTITLE);
}

void up_next_on_playback_active(u8 *ui) {
    if (!g_up_next.active_screen || g_up_next.timer_armed)
        return;
    if (!ui || !un_active_list_view()) {
        g_up_next.active_screen = 0u;
        return;
    }
    up_next_on_progress_tick(ui);
    un_arm_timer();
}

int up_next_ui_event(void *owner, void *event) {
    if (event && WORD(event, 4u) == TAG_TIME && WORD(event, 8u) == (u32)g_up_next.ui_timer) {
        g_up_next.timer_armed = 0u;
        u8 *ui = *(u8 *volatile *)FW_MEDIA_UI_PTR;
        if (!g_up_next.active_screen || !ui || !un_active_list_view()) {
            g_up_next.active_screen = 0u;
            un_stop_timer();
            return 1;
        }
        up_next_on_progress_tick(ui);
        u8 *audio = (u8 *)0;
        if (un_resolve_queue(ui, 0, 0, &audio, 0, 0, 0) && WORD(audio, 0x2768u) == 1u)
            un_arm_timer();
        else
            un_stop_timer();
        return 1;
    }
#ifdef UP_NEXT_OWN_UI_EVENT
    return CALL(FW_A_0007C954, int (*)(void *, void *))(owner, event);
#else
    (void)owner;
    return 0;
#endif
}

static int un_preflight(u8 *ui) {
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item)) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        g_up_next.cache_valid = 0u;
        return 0;
    }
    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);
    un_ensure_shuffle_ready_locked(audio, queue, cur_item);
    u32 total = (u32)HALF(q_root, 0x2Eu);
    i32 cur_idx = (total > 0u) ? un_item_rank_locked(audio, queue, cur_item) : -1;
    if (cur_idx >= 0 && (u32)cur_idx < total)
        un_recompute_remaining_cache_locked(app, audio, queue, q_root, cur_item, cur_idx);
    else
        g_up_next.cache_valid = 0u;
    if (lock)
        FW_DB_UNLOCK(lock);
    if (total == 0u)
        return 0;

    g_up_next.pending_sel = UN_SEL_CURRENT;
    g_up_next.staged_row = 0u;
    g_up_next.staged_item = (const u8 *)0;
    g_up_next.staged_valid = 0u;
    g_up_next.last_disp_cnt = 0xFFFFu;
    g_up_next.last_disp_min = UN_DISP_UNSET;
    return 1;
}

static int un_sync_list_view(u8 *ui) {
    u8 *lv = un_active_list_view();
    if (!lv)
        return 0;
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item))
        return 0;

    i32 orig_sel = FW_LIST_GET_SELECTED(lv);
    i32 orig_top = un_read_top_row(lv);
    i32 vis = SWORD(lv, 0xACu);
    if (vis <= 0)
        vis = 4;

    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);
    un_ensure_shuffle_ready_locked(audio, queue, cur_item);
    u32 total = (u32)HALF(q_root, 0x2Eu);
    i32 cur_idx = un_item_rank_locked(audio, queue, cur_item);
    if (total > 0u && cur_idx >= 0 && (u32)cur_idx < total)
        un_recompute_remaining_cache_locked(app, audio, queue, q_root, cur_item, cur_idx);
    if (lock)
        FW_DB_UNLOCK(lock);
    if (total == 0u)
        return 0;
    if (cur_idx < 0 || (u32)cur_idx >= total)
        cur_idx = 0;

    if (total != g_up_next.last_total) {
        g_up_next.last_total = total;
        un_notify_prop(ui, TAG_VMAX, UN_PROP_LIST);
    }
    un_notify_prop(ui, TAG_VVAL, UN_PROP_LIST);
    if (g_up_next.cache_valid) {
        (void)un_update_subtitle_from_cache(audio, cur_item, 0, 0);
        un_notify_prop(ui, TAG_STR, UN_PROP_SUBTITLE);
    }

    i32 max_top = ((i32)total > vis) ? ((i32)total - vis) : 0;
    u32 mode = g_up_next.pending_sel;
    g_up_next.pending_sel = UN_SEL_CLAMP;

    i32 sel = 0;
    i32 top = 0;
    if (mode == UN_SEL_CURRENT) {
        sel = cur_idx;
        top = (sel >= 1) ? (sel - 1) : 0;
    } else if (mode == UN_SEL_CLAMP) {
        sel = orig_sel;
        if (sel < 0)
            sel = 0;
        if ((u32)sel >= total)
            sel = (i32)(total - 1u);
        top = orig_top;
        if (top < 0)
            top = 0;
        if (top > max_top)
            top = max_top;
        if (sel < top)
            top = sel;
        else if (sel >= top + vis)
            top = sel - vis + 1;
    } else {
        sel = (i32)mode;
        if (sel < 0)
            sel = 0;
        if ((u32)sel >= total)
            sel = (i32)(total - 1u);
        top = orig_top;
        if (top < 0)
            top = 0;
        if (top > max_top)
            top = max_top;
        if (sel < top || sel >= top + vis)
            top = (sel >= 1) ? (sel - 1) : 0;
    }

    if (top < 0)
        top = 0;
    if (top > max_top)
        top = max_top;
    un_apply_list_viewport(lv, sel, top);
    g_up_next.active_screen = 1u;
    if (WORD(audio, 0x2768u) == 1u)
        un_arm_timer();
    else
        un_stop_timer();
    return 1;
}

static int un_jump_selected(u8 *ui) {
    u8 *lv = un_active_list_view();
    if (!lv)
        return 0;
    i32 r = FW_LIST_GET_SELECTED(lv);
    if (r < 0)
        return 0;

    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item))
        return 0;

    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);
    un_ensure_shuffle_ready_locked(audio, queue, cur_item);
    u32 total = (u32)HALF(q_root, 0x2Eu);
    u8 *target = ((u32)r < total) ? un_item_at_locked(audio, queue, (u32)r) : (u8 *)0;
    if (lock)
        FW_DB_UNLOCK(lock);
    if (!target)
        return 0;

    if (target == cur_item && WORD(audio, 0x2768u) != 0u)
        return 1;

    if (BYTE(ui, 0x190Au) != 0u)
        FW_EXIT_SCRUB(ui);
    un_flush_gapless(app);

    if (FW_PLAY_ITEM(audio, target, 0u) != 0)
        return 0;
    WORD(ui, 0x191Cu) = 0u;
    FW_MUSIC_UI_REFRESH(ui);
    return 1;
}

static int un_stage_hold(u8 *ui) {
    g_up_next.pending_sel = UN_SEL_CLAMP;
    u8 *lv = un_active_list_view();
    if (!lv) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }
    i32 r = FW_LIST_GET_SELECTED(lv);
    if (r < 0) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }

    u8 *query = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, 0, &audio, &queue, &q_root, &cur_item)) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }

    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);
    un_ensure_shuffle_ready_locked(audio, queue, cur_item);
    u32 total = (u32)HALF(q_root, 0x2Eu);
    u8 *target = ((u32)r < total) ? un_item_at_locked(audio, queue, (u32)r) : (u8 *)0;
    i32 cur_idx = un_item_rank_locked(audio, queue, cur_item);
    if (lock)
        FW_DB_UNLOCK(lock);

    if (!target || cur_idx < 0 || (u32)cur_idx >= total) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }

    if (target != cur_item) {
        g_up_next.staged_row = (u32)r;
        g_up_next.staged_item = target;
        g_up_next.staged_valid = 1u;
        return 1;
    }

    if ((u32)cur_idx + 1u < total) {
        g_up_next.staged_row = (u32)cur_idx;
        g_up_next.staged_item = cur_item;
        g_up_next.staged_valid = 1u;
        return 2;
    }

    g_up_next.staged_valid = 0u;
    g_up_next.staged_item = (const u8 *)0;
    return 0;
}

static int un_move_next(u8 *ui) {
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item)) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }

    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);
    un_ensure_shuffle_ready_locked(audio, queue, cur_item);

    u8 *target = un_find_staged_item_locked(audio, queue, q_root);
    if (!target || target == cur_item) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    i32 cur_idx = un_item_rank_locked(audio, queue, cur_item);
    i32 target_idx = un_item_rank_locked(audio, queue, target);
    if (cur_idx < 0 || target_idx < 0) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    if ((u32)target_idx == (u32)cur_idx + 1u) {
        if (!un_queue_is_aliased(query, queue))
            BYTE(target, 0x1Du) = (u8)(BYTE(target, 0x1Du) | 0x80u);
        g_up_next.pending_sel = (u32)target_idx;
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        g_up_next.cache_valid = 0u;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 1;
    }

    if (un_queue_is_aliased(query, queue)) {
        if (!un_detach_if_aliased_locked(query, audio, &queue, &q_root, &cur_item)) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        target = un_item_at_locked(audio, queue, (u32)target_idx);
        if (!target || target == cur_item) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
    }

    un_flush_gapless(app);

    if ((BYTE(queue, 0xE4u) & 1u) == 0u || BYTE(audio, 0x233u) != 0u) {
        if (!un_normalize_queue_order_locked(audio, queue, q_root)) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
    }

    u32 pos[2];
    pos[0] = (u32)q_root;
    pos[1] = (u32)cur_item;
    FW_UNLINK_ITEM(target, 0u);
    FW_LINK_ITEM(target, pos, 0u);
    BYTE(target, 0x1Du) = (u8)(BYTE(target, 0x1Du) | 0x80u);

    if ((BYTE(queue, 0xE4u) & 3u) == 3u) {
        u32 total = (u32)HALF(q_root, 0x2Eu);
        u32 cur_key = WORD(cur_item, 0x24u);
        u32 rev = ((u32)BYTE(queue, 0xE5u) >> 1) & 1u;
        u32 steps = 0u;
        for (u8 *it = (u8 *)WORD(q_root, 0x20u); it && steps < total; it = (u8 *)WORD(it, 0x08u), ++steps) {
            if (it == target)
                continue;
            u32 k = WORD(it, 0x24u);
            if ((rev == 0u && k > cur_key) || (rev != 0u && k >= cur_key))
                WORD(it, 0x24u) = k + 1u;
        }
        WORD(target, 0x24u) = (rev == 0u) ? (cur_key + 1u) : cur_key;
        WORD(queue, 0xE0u) = WORD(queue, 0xE0u) + 1u;
        FW_INVALIDATE_SLOT(queue, 2u);
    }

    i32 new_cur_idx = un_item_rank_locked(audio, queue, cur_item);
    g_up_next.pending_sel = (new_cur_idx >= 0) ? ((u32)new_cur_idx + 1u) : 0u;
    g_up_next.staged_valid = 0u;
    g_up_next.staged_item = (const u8 *)0;
    g_up_next.cache_valid = 0u;
    if (lock)
        FW_DB_UNLOCK(lock);

    FW_PLAYLIST_CHANGED(queue);
    FW_MUSIC_UI_REFRESH(ui);
    return 1;
}

static int un_remove(u8 *ui) {
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item)) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }

    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);
    un_ensure_shuffle_ready_locked(audio, queue, cur_item);

    u8 *target = un_find_staged_item_locked(audio, queue, q_root);
    if (!target || target == cur_item) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    i32 old_idx = un_item_rank_locked(audio, queue, target);
    i32 cur_idx = un_item_rank_locked(audio, queue, cur_item);
    if (old_idx < 0 || cur_idx < 0) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    if (un_queue_is_aliased(query, queue)) {
        if (!un_detach_if_aliased_locked(query, audio, &queue, &q_root, &cur_item)) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        target = un_item_at_locked(audio, queue, (u32)old_idx);
        if (!target || target == cur_item) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
    }

    if ((u32)old_idx == (u32)cur_idx + 1u)
        un_flush_gapless(app);

    FW_REMOVE_ITEM(target);
    u32 new_total = (u32)HALF(q_root, 0x2Eu);
    g_up_next.pending_sel = ((u32)old_idx < new_total)
                            ? (u32)old_idx
                            : ((new_total > 0u) ? (new_total - 1u) : 0u);
    g_up_next.staged_valid = 0u;
    g_up_next.staged_item = (const u8 *)0;
    g_up_next.cache_valid = 0u;
    if (lock)
        FW_DB_UNLOCK(lock);

    FW_PLAYLIST_CHANGED(queue);
    FW_MUSIC_UI_REFRESH(ui);
    return 1;
}

static int un_clear_upcoming(u8 *ui) {
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item)) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }

    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);
    un_ensure_shuffle_ready_locked(audio, queue, cur_item);

    u32 total = (u32)HALF(q_root, 0x2Eu);
    i32 cur_idx = un_item_rank_locked(audio, queue, cur_item);
    if (cur_idx < 0 || (u32)cur_idx >= total) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    if ((u32)cur_idx + 1u >= total) {
        g_up_next.pending_sel = (u32)cur_idx;
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 1;
    }

    if (!un_detach_if_aliased_locked(query, audio, &queue, &q_root, &cur_item)) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    un_flush_gapless(app);

    u32 sort = 0u;
    u32 rev = 0u;
    un_sort_params(audio, queue, &sort, &rev);
    u8 e4 = BYTE(queue, 0xE4u);
    u8 album_mode = BYTE(audio, 0x233u);

    if ((e4 & 3u) == 3u && rev == 0u && album_mode == 0u) {
        u32 cur_key = WORD(cur_item, 0x24u);
        u32 steps = 0u;
        for (u8 *it = (u8 *)WORD(q_root, 0x20u); it && steps < total; ++steps) {
            u8 *next = (u8 *)WORD(it, 0x08u);
            if (it != cur_item && WORD(it, 0x24u) > cur_key)
                FW_REMOVE_ITEM(it);
            it = next;
        }
    } else if ((e4 & 1u) == 0u && rev == 0u && album_mode == 0u && WORD(queue, 0xA8u) <= 1u) {
        u32 steps = 0u;
        for (u8 *it = (u8 *)WORD(cur_item, 0x08u); it && steps < total; ++steps) {
            u8 *next = (u8 *)WORD(it, 0x08u);
            if (it != cur_item)
                FW_REMOVE_ITEM(it);
            it = next;
        }
    } else {
        for (u32 i = total; i-- > (u32)cur_idx + 1u; ) {
            u8 *it = un_item_at_locked(audio, queue, i);
            if (it && it != cur_item)
                FW_REMOVE_ITEM(it);
        }
    }

    g_up_next.pending_sel = (u32)cur_idx;
    g_up_next.staged_valid = 0u;
    g_up_next.staged_item = (const u8 *)0;
    g_up_next.cache_valid = 0u;
    if (lock)
        FW_DB_UNLOCK(lock);

    FW_PLAYLIST_CHANGED(queue);
    FW_MUSIC_UI_REFRESH(ui);
    return 1;
}

static int un_save_to_otg(u8 *ui) {
    u8 *query = (u8 *)0;
    u8 *app = (u8 *)0;
    u8 *audio = (u8 *)0;
    u8 *queue = (u8 *)0;
    u8 *q_root = (u8 *)0;
    u8 *cur_item = (u8 *)0;
    if (!un_resolve_queue(ui, &query, &app, &audio, &queue, &q_root, &cur_item)) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        return 0;
    }

    u8 *lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);

    queue = (u8 *)WORD(query, 0x44u);
    cur_item = (u8 *)WORD(audio, 0x2A8u);
    q_root = queue ? (u8 *)WORD(queue, 0x24u) : (u8 *)0;
    u8 *otg = (u8 *)WORD(query, 0x48u);
    if (!queue || !q_root || !cur_item ||
        WORD(audio, 0x2A4u) != (u32)queue ||
        WORD(cur_item, 0x00u) != (u32)queue ||
        !otg || queue == otg || WORD(otg, 0x24u) == 0u) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    un_ensure_shuffle_ready_locked(audio, queue, cur_item);
    u32 total = (u32)HALF(q_root, 0x2Eu);
    i32 cur_idx = (total > 0u && total <= UN_MAX_QUEUE)
                  ? un_item_rank_locked(audio, queue, cur_item)
                  : -1;
    if (cur_idx < 0 || (u32)cur_idx >= total) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    u8 e4 = BYTE(queue, 0xE4u);
    u32 rev = ((u32)BYTE(queue, 0xE5u) >> 1) & 1u;
    u8 album_mode = BYTE(audio, 0x233u);
    u32 a8 = WORD(queue, 0xA8u);
    int fast_seq = ((e4 & 1u) == 0u && album_mode == 0u && a8 <= 1u);
    int fast_shuf = ((e4 & 3u) == 3u && album_mode == 0u && a8 <= 2u);

    u32 rem_count = 0u;
    if (fast_seq) {
        u32 steps = 0u;
        u8 *it = cur_item;
        while (it && steps < total) {
            if (un_item_is_playable(it) &&
                !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it))
                ++rem_count;
            it = (u8 *)WORD(it, (rev == 0u) ? 0x08u : 0x0Cu);
            ++steps;
        }
    } else if (fast_shuf) {
        u32 cur_key = WORD(cur_item, 0x24u);
        u32 steps = 0u;
        for (u8 *it = (u8 *)WORD(q_root, 0x20u); it && steps < total; it = (u8 *)WORD(it, 0x08u), ++steps) {
            u32 k = WORD(it, 0x24u);
            if (it == cur_item || (rev == 0u && k > cur_key) || (rev != 0u && k < cur_key)) {
                if (un_item_is_playable(it) &&
                    !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it))
                    ++rem_count;
            }
        }
    } else {
        for (u32 i = (u32)cur_idx; i < total; ++i) {
            u8 *it = un_item_at_locked(audio, queue, i);
            if (!it)
                break;
            if (un_item_is_playable(it) &&
                !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it))
                ++rem_count;
        }
    }

    u8 *otg_root = (u8 *)WORD(otg, 0x24u);
    u32 otg_count = (u32)HALF(otg_root, 0x2Eu);
    if (rem_count == 0u || otg_count + rem_count > UN_MAX_OTG) {
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    u8 *first_new = (u8 *)0;
    u8 *last_new = (u8 *)0;
    u32 inserted = 0u;
    int oom = 0;

    if (fast_seq) {
        u32 steps = 0u;
        u8 *it = cur_item;
        while (it && steps < total) {
            if (un_item_is_playable(it) &&
                !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it)) {
                u8 *ni = FW_CLONE_ITEM(it, otg, 0, 0u);
                if (!ni) {
                    oom = 1;
                    break;
                }
                if (!first_new)
                    first_new = ni;
                last_new = ni;
                ++inserted;
            }
            it = (u8 *)WORD(it, (rev == 0u) ? 0x08u : 0x0Cu);
            ++steps;
        }
    } else {
        for (u32 i = (u32)cur_idx; i < total; ++i) {
            u8 *it = un_item_at_locked(audio, queue, i);
            if (!it)
                break;
            if (un_item_is_playable(it) &&
                !un_item_is_skipped_by_shuffle(app, audio, queue, cur_item, it)) {
                u8 *ni = FW_CLONE_ITEM(it, otg, 0, 0u);
                if (!ni) {
                    oom = 1;
                    break;
                }
                if (!first_new)
                    first_new = ni;
                last_new = ni;
                ++inserted;
            }
        }
    }

    if (oom || inserted == 0u) {
        u8 *p = first_new;
        while (p) {
            u8 *next = (p == last_new) ? (u8 *)0 : (u8 *)WORD(p, 0x08u);
            FW_REMOVE_ITEM(p);
            if (p == last_new)
                break;
            p = next;
        }
        g_up_next.staged_valid = 0u;
        g_up_next.staged_item = (const u8 *)0;
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    BYTE(app, 0xB46u) = 1u;
    g_up_next.staged_valid = 0u;
    g_up_next.staged_item = (const u8 *)0;
    if (lock)
        FW_DB_UNLOCK(lock);

    FW_MUSIC_UI_REFRESH(ui);
    return 1;
}

static int un_on_leave(void) {
    g_up_next.active_screen = 0u;
    un_stop_timer();
    return 1;
}

int up_next_dispatch(u8 *ui, int op) {
    switch (op) {
    case -9:             return un_preflight(ui);
    case -10:            return un_sync_list_view(ui);
    case -11:            return un_jump_selected(ui);
    case -12:            return un_stage_hold(ui);
    case -13:            return un_move_next(ui);
    case -14:            return un_remove(ui);
    case -15:            return un_clear_upcoming(ui);
    case UN_OP_SAVE_OTG: return un_save_to_otg(ui);
    case UN_OP_LEAVE:    return un_on_leave();
    default:             return 0;
    }
}
