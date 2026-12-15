/* Track-list Hold-Center "Play Next" & contextual actions for Mini 2G 1.4.1.
 * Hooked at MusicUI::sel_EE (0x1C7EDC, stock 0x000ABD98).
 * Single 4-byte .bss slot (g_play_next_ctx), zero .data, zero .rodata, zero *div*.
 */
#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define WORD(p, o) (*(volatile u32 *)((u8 *)(p) + (o)))
#define HALF(p, o) (*(volatile u16 *)((u8 *)(p) + (o)))
#define BYTE(p, o) (*(volatile u8 *)((u8 *)(p) + (o)))
#define CALL(a, t) ((t)(a))

#define PLAY_NEXT_MAX_QUEUE 16384u
#define PN_CTX_VALID        0x80000000u
#define UN_OP_SAVE_OTG      ((int)0xFB000001u)
#define UN_OP_LEAVE         ((int)0xFB000002u)

#ifdef PLAY_NEXT_WITH_GAPLESS
extern volatile u32 gapless_handoff_state[];
#endif

#ifdef PLAY_NEXT_WITH_MEDIA_FILTER
extern int media_item_is_excluded(u8 *query, u8 *src_pl, u8 *item);
#endif

#ifdef PLAY_NEXT_WITH_ARTIST_CHRONO
extern int artist_chrono_is_all_songs(u8 *query, u8 *src_pl, u32 sort_order);
extern u8 *artist_chrono_nth_song(u8 *query, u8 *src_pl, u32 filter_flag, u32 n);
#endif

#define FW_ADD_OTG_SONG        CALL(FW_A_000ABD98, int (*)(u8 *, int))
#define FW_ADD_OTG_AUDIOBOOK   CALL(FW_A_000AB96C, int (*)(u8 *, int))
#define FW_REMOVE_OTG_ROW      CALL(FW_A_000B6D40, int (*)(u8 *, int))
#define FW_OTG_ROW_VALID       CALL(FW_A_0008DDDC, int (*)(u8 *, int))
#define FW_DB_LOCK             CALL(FW_A_00093A78, void (*)(u8 *))
#define FW_DB_UNLOCK           CALL(FW_A_000D8170, void (*)(u8 *))
#define FW_QUERY_CUR_PL        CALL(FW_A_000693D0, u8 *(*)(u8 *))
#define FW_QUERY_SORT_ORDER    CALL(FW_A_0007593C, u32 (*)(u8 *))
#define FW_ITEM_AT             CALL(FW_A_0006B614, u8 *(*)(u8 *, u32, u32, u32))
#define FW_QUERY_ITEM_MATCHES  CALL(FW_A_0004C5EC, int (*)(u8 *, u8 *))
#define FW_CLONE_ITEM          CALL(FW_A_00046FAC, u8 *(*)(u8 *, u8 *, u32 *, u32))
#define FW_DESTROY_EPHEM_QUEUE CALL(FW_A_000514C8, void (*)(u8 *))
#define FW_DESTROY_PLAYLIST    CALL(FW_A_000514F8, void (*)(u8 *, u32))
#define FW_CREATE_EPHEM_QUEUE  CALL(FW_A_000985C0, int (*)(u8 *, u8 **))
#define FW_SET_REPEAT          CALL(FW_A_000C4BC0, void (*)(u8 *, u32))
#define FW_SET_SHUFFLE         CALL(FW_A_000C4C20, void (*)(u8 *, u32))
#define FW_BUILD_SHUFFLE       CALL(FW_A_000C996C, int (*)(u8 *, u8 *, u32))
#define FW_INVALIDATE_SLOT     CALL(FW_A_00051AB8, void (*)(u8 *, u32))
#define FW_MSND_UNREGISTER     CALL(FW_A_000D7E90, void (*)(u8 *, u8 *))
#define FW_MSND_REGISTER       CALL(FW_A_00092664, void (*)(u8 *, u8 *))
#define FW_AUDIO_ACTIVE_REQ    CALL(FW_A_00061E20, u8 *(*)(u8 *))
#define FW_AUDIO_START_ITEM    CALL(FW_A_000A2EC0, int (*)(u8 *, u8 *, u32))
#define FW_PLAYLIST_CHANGED    CALL(FW_A_000A4768, void (*)(u8 *))
#define FW_AUDIO_NOTIFY_STATE  CALL(FW_A_000DA658, void (*)(u8 *))
#define FW_MUSIC_UI_REFRESH    CALL(FW_A_000D9478, void (*)(u8 *))
#ifdef PLAY_NEXT_WITH_QUEUE_ACTIONS
#define FW_SELECT_ALBUM        CALL(FW_A_000BE920, int (*)(u8 *, int))
#define FW_QUERY_ALBUM_COUNT   CALL(FW_A_0006E3D0, u32 (*)(u8 *))
#define FW_REMOVE_ITEM         CALL(FW_A_0004F610, int (*)(u8 *))
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
#define PLAY_NEXT_MAX_OTG 1000u
#define FW_EVAL_SMART_PL  CALL(FW_A_000DAB64, int (*)(u8 *, int))
#endif
#ifdef PLAY_NEXT_WITH_BROWSE_ACTIONS
#ifdef PLAY_NEXT_WITH_BROWSE_BACKSTACK
#include "../browse_backstack/browse_backstack.h"
#endif
#define BA_CTX_RESOLVED        0x40000000u
#define FW_QUERY_RESET         CALL(FW_A_000BFC14, int (*)(u8 *, int))
#define FW_MUSIC_SET_SORT_CTX  CALL(FW_A_000DB440, void (*)(u8 *, int))
#define FW_TRK_ALBUM_PTR       CALL(FW_A_00074ADC, int (*)(u8 *, u16 **, u32 *))
#define FW_TRK_ARTIST_PTR      CALL(FW_A_00074B28, int (*)(u8 *, u16 **, u32 *))
#define FW_UTF16_ICMP          CALL(FW_A_00040CDC, int (*)(u8 *, const u16 *, u32, const u16 *, u32))
#define FW_QUERY_ALBUM_NAME    CALL(FW_A_0006B7E4, int (*)(u8 *, int, u16 *))
#ifndef PLAY_NEXT_WITH_MEDIA_FILTER
#define FW_IS_AUDIBLE_TRK      CALL(FW_A_000A6D2C, int (*)(u8 *, int))
#define FW_BUILD_TRK_PATH      CALL(FW_A_000D57E8, int (*)(u8 *, char *))
#define FW_IS_AUDIOBOOK_PATH   CALL(FW_A_0008CF08, int (*)(const char *))
#endif
#endif
#endif

static u32 g_play_next_ctx;

#ifdef PLAY_NEXT_WITH_QUEUE_ACTIONS
static void invalidate_next_prefetch_cond(u8 *app, int clear_gapless) {
    if (app)
        WORD(app, 0xB54) = 0u;
#ifdef PLAY_NEXT_WITH_GAPLESS
    /* Clear PROSPECT (+44) first before clearing NEXT_ITEM (+48) and NEXT_ID (+52). */
    if (clear_gapless) {
        gapless_handoff_state[44 / 4] = 0u;
        gapless_handoff_state[48 / 4] = 0u;
        gapless_handoff_state[52 / 4] = 0u;
    }
#else
    (void)clear_gapless;
#endif
}
#else
static void invalidate_next_prefetch(u8 *app) {
    if (app)
        WORD(app, 0xB54) = 0u;
#ifdef PLAY_NEXT_WITH_GAPLESS
    /* Clear PROSPECT (+44) first before clearing NEXT_ITEM (+48) and NEXT_ID (+52). */
    gapless_handoff_state[44 / 4] = 0u;
    gapless_handoff_state[48 / 4] = 0u;
    gapless_handoff_state[52 / 4] = 0u;
#endif
}
#endif

static u8 *resolve_source_item(u8 *query, u32 kind, u32 row) {
    u8 *src_pl;
    if (kind == 2u) {
        src_pl = (u8 *)WORD(query, 0x48);
        if (!src_pl)
            return 0;
        u8 *root = (u8 *)WORD(src_pl, 0x24);
        if (!root || row >= HALF(root, 0x2E))
            return 0;
        u8 *it = FW_ITEM_AT(src_pl, 1u, 0u, row);
        if (!it || (BYTE(it, 0x1D) & 1u) != 0u || WORD(it, 0x20) == 0u)
            return 0;
        return it;
    }

    if (kind == 0u)
        src_pl = FW_QUERY_CUR_PL(query);
    else if (kind == 1u)
        src_pl = (u8 *)WORD(query, 0x54);
    else
        return 0;

    if (!src_pl)
        return 0;
    u8 *root = (u8 *)WORD(src_pl, 0x24);
    if (!root)
        return 0;

    u32 total = HALF(root, 0x2E);
    u32 sort_order = FW_QUERY_SORT_ORDER(query);
    u32 filter_flag = BYTE(query, 0xA78);
#ifdef PLAY_NEXT_WITH_ARTIST_CHRONO
    if (kind == 0u && artist_chrono_is_all_songs(query, src_pl, sort_order))
        return artist_chrono_nth_song(query, src_pl, filter_flag, row);
#endif
    u32 rem = row;

    for (u32 i = 0u; i < total; ++i) {
        u8 *it = FW_ITEM_AT(src_pl, sort_order, filter_flag, i);
        if (!it)
            break;
        if (!FW_QUERY_ITEM_MATCHES(query, it))
            continue;
#ifdef PLAY_NEXT_WITH_MEDIA_FILTER
        if (kind == 0u && BYTE(query, 0xAB5) == 0u &&
            src_pl != (u8 *)WORD(query, 0x58) &&
            media_item_is_excluded(query, src_pl, it))
            continue;
#endif
        if (rem == 0u)
            return ((BYTE(it, 0x1D) & 1u) == 0u && WORD(it, 0x20) != 0u) ? it : 0;
        --rem;
    }
    return 0;
}

static u8 *detach_otg_queue(u8 *query, u8 *audio, u8 *otg, u8 *cur_item, u8 **out_cur) {
    u8 *otg_root = (u8 *)WORD(otg, 0x24);
    if (!otg_root)
        return 0;
    u32 total = HALF(otg_root, 0x2E);
    if (total == 0u || total >= PLAY_NEXT_MAX_QUEUE)
        return 0;

    u8 *new_q = 0;
    if (FW_CREATE_EPHEM_QUEUE(query, &new_q) != 0 || !new_q)
        return 0;

    FW_SET_REPEAT(new_q, HALF(otg, 0xDC));

    u8 *new_cur = 0;
    for (u32 i = 0u; i < total; ++i) {
        u8 *it = FW_ITEM_AT(otg, 1u, 0u, i);
        u8 *cloned = it ? FW_CLONE_ITEM(it, new_q, 0, 0u) : 0;
        if (!cloned) {
            FW_DESTROY_PLAYLIST(new_q, 0u);
            return 0;
        }
        BYTE(cloned, 0x1D) = (u8)((BYTE(cloned, 0x1D) & ~0x80u) | (BYTE(it, 0x1D) & 0x80u));
        WORD(cloned, 0x24) = WORD(it, 0x24);
        if (it == cur_item)
            new_cur = cloned;
    }

    if (!new_cur) {
        FW_DESTROY_PLAYLIST(new_q, 0u);
        return 0;
    }

    BYTE(new_q, 0xE4) = (u8)((BYTE(new_q, 0xE4) & ~0x03u) | (BYTE(otg, 0xE4) & 0x03u));
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
    BYTE(new_q, 0xE5) = (u8)((BYTE(new_q, 0xE5) & ~0x80u) | (BYTE(otg, 0xE5) & 0x80u));
#endif
    WORD(new_q, 0xE0) = WORD(otg, 0xE0);
    FW_INVALIDATE_SLOT(new_q, 2u);
    BYTE(otg, 0xE4) = (u8)(BYTE(otg, 0xE4) & ~0x02u);

    FW_MSND_UNREGISTER(otg + 0x2C, audio + 0x26C);
    FW_MSND_REGISTER(new_q + 0x2C, audio + 0x26C);

    u32 old_id = WORD(cur_item, 0x10);
    u32 new_id = WORD(new_cur, 0x10);

    WORD(query, 0x44) = (u32)new_q;
    WORD(audio, 0x2A4) = (u32)new_q;
    WORD(audio, 0x2A8) = (u32)new_cur;

    u32 part_cnt = WORD(audio, 0x2748);
    u8 *parts = (u8 *)WORD(audio, 0x274C);
    if (parts && part_cnt <= 256u) {
        for (u32 p = 0u; p < part_cnt; ++p) {
            u8 *pe = parts + p * 20u;
            if (WORD(pe, 0x00) == old_id)
                WORD(pe, 0x00) = new_id;
        }
    }

    u8 *req = FW_AUDIO_ACTIVE_REQ(audio);
    if (req) {
        if (WORD(req, 0x08) == old_id)
            WORD(req, 0x08) = new_id;
        if (WORD(req, 0x1C) == old_id)
            WORD(req, 0x1C) = new_id;
    }

    *out_cur = new_cur;
    return new_q;
}

#ifdef PLAY_NEXT_WITH_UP_NEXT
extern int up_next_dispatch(u8 *music_ui, int op);
#endif

#if defined(PLAY_NEXT_WITH_UP_NEXT) || defined(PLAY_NEXT_WITH_PLAYLIST_ACTIONS)
u8 *play_next_detach_otg_queue(u8 *query, u8 *audio, u8 *otg, u8 *cur_item, u8 **out_cur) {
    return detach_otg_queue(query, audio, otg, cur_item, out_cur);
}
#endif

#ifdef PLAY_NEXT_WITH_QUEUE_ACTIONS
static int select_album_preserve_mode(u8 *music_ui, u32 row) {
    if (!music_ui || row < 1u)
        return 0;
    u8 *query = (u8 *)WORD(music_ui, 0x1C);
    if (!query || (row - 1u) >= FW_QUERY_ALBUM_COUNT(query))
        return 0;
    u8 saved_mode = BYTE(music_ui, 0x18A5);
    int rc = FW_SELECT_ALBUM(music_ui, (int)row);
    BYTE(music_ui, 0x18A5) = saved_mode;
    return rc ? 1 : 0;
}

#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
/* Kind 5: an artist row of Music -> Artists. Selecting the artist and then "All" albums
 * leaves the query filtered to that artist only, so the album (kind 3) walk below queues
 * every one of the artist's songs in album / disc / track order.
 */
#define FW_SELECT_ARTIST      CALL(FW_A_000BEAFC, int (*)(u8 *, int))
#define FW_QUERY_ARTIST_COUNT CALL(0x0006E454, u32 (*)(u8 *))
static int select_artist_preserve_mode(u8 *music_ui, u32 row) {
    if (!music_ui || row < 1u)
        return 0;
    u8 *query = (u8 *)WORD(music_ui, 0x1C);
    if (!query || (row - 1u) >= FW_QUERY_ARTIST_COUNT(query))
        return 0;
    u8 saved_mode = BYTE(music_ui, 0x18A5);
    int rc = FW_SELECT_ARTIST(music_ui, (int)row);
    if (rc)
        rc = FW_SELECT_ALBUM(music_ui, 0);
    BYTE(music_ui, 0x18A5) = saved_mode;
    return rc ? 1 : 0;
}
#define KIND_IS_GROUP(k) ((k) == 3u || (k) == 5u)
#define SELECT_GROUP(ui, k, row) \
    ((k) == 5u ? select_artist_preserve_mode((ui), (row)) : select_album_preserve_mode((ui), (row)))
#else
#define KIND_IS_GROUP(k) ((k) == 3u)
#define SELECT_GROUP(ui, k, row) select_album_preserve_mode((ui), (row))
#endif

static int album_item_matches(u8 *query, u8 *src_pl, u8 *it) {
    if (!it || (BYTE(it, 0x1D) & 1u) != 0u)
        return 0;
    u8 *trk = (u8 *)WORD(it, 0x20);
    if (!trk)
        return 0;
    if (src_pl == (u8 *)WORD(query, 0x50) && (BYTE(trk, 0xA6) & 1u) != 0u)
        return 0;
    if (!FW_QUERY_ITEM_MATCHES(query, it))
        return 0;
#ifdef PLAY_NEXT_WITH_MEDIA_FILTER
    if (BYTE(query, 0xAB5) == 0u &&
        src_pl != (u8 *)WORD(query, 0x58) &&
        media_item_is_excluded(query, src_pl, it))
        return 0;
#endif
    return 1;
}

static void rollback_spliced_range(u8 *first_new, u8 *last_new) {
    u8 *it = first_new;
    while (it) {
        u8 *next = (it == last_new) ? 0 : (u8 *)WORD(it, 0x08);
        FW_REMOVE_ITEM(it);
        it = next;
    }
}

#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
static u8 *resolve_playlist_by_row(u8 *query, u32 row) {
    if (!query)
        return 0;
    u32 pl_cnt = WORD(query, 0xA80);
    u8 **pl_arr = (u8 **)WORD(query, 0xA7C);
    if (!pl_arr || pl_cnt < 2u || pl_cnt > 4096u || row >= (pl_cnt - 1u))
        return 0;
    u8 *pl = pl_arr[row + 1u];
    return (pl && WORD(pl, 0x24) != 0u) ? pl : 0;
}

static int playlist_item_valid(u8 *it) {
    return (it && (BYTE(it, 0x1D) & 1u) == 0u && WORD(it, 0x20) != 0u) ? 1 : 0;
}

static u32 count_playlist_valid_items(u8 *src_pl) {
    u8 *rt = src_pl ? (u8 *)WORD(src_pl, 0x24) : 0;
    if (!rt)
        return 0u;
    u32 total = HALF(rt, 0x2E);
    u32 cnt = 0u;
    for (u32 i = 0u; i < total; ++i) {
        u8 *it = FW_ITEM_AT(src_pl, 1u, 0u, i);
        if (!it)
            break;
        if (playlist_item_valid(it))
            ++cnt;
    }
    return cnt;
}

static int queue_is_aliased_playlist(u8 *query, u8 *queue, u8 *src_pl) {
    if (!queue)
        return 0;
    if (src_pl && queue == src_pl)
        return 1;
    if (!query)
        return 0;
    if (queue == (u8 *)WORD(query, 0x48) ||
        queue == (u8 *)WORD(query, 0x50) ||
        queue == (u8 *)WORD(query, 0x54) ||
        queue == (u8 *)WORD(query, 0x58))
        return 1;
    u32 pl_cnt = WORD(query, 0xA80);
    u8 **pl_arr = (u8 **)WORD(query, 0xA7C);
    if (pl_arr && pl_cnt <= 4096u) {
        for (u32 i = 0u; i < pl_cnt; ++i) {
            if (pl_arr[i] == queue)
                return 1;
        }
    }
    return 0;
}

static int stage_playlist_op(u8 *music_ui, u32 row) {
    u8 *query = music_ui ? (u8 *)WORD(music_ui, 0x1C) : 0;
    u8 *src_pl = (music_ui && query && row <= 0x007FFFFFu) ? resolve_playlist_by_row(query, row) : 0;
    if (!src_pl) {
        g_play_next_ctx = 0u;
        return 0;
    }

    FW_EVAL_SMART_PL(src_pl, 0);

    u8 *lock = (u8 *)WORD(query, 0xA70);
    if (lock)
        FW_DB_LOCK(lock);

    u32 cnt = 0u;
    int is_otg = 0;
    if (resolve_playlist_by_row(query, row) == src_pl) {
        cnt = count_playlist_valid_items(src_pl);
        is_otg = (src_pl == (u8 *)WORD(query, 0x48)) ? 1 : 0;
    }

    if (lock)
        FW_DB_UNLOCK(lock);

    if (cnt == 0u) {
        g_play_next_ctx = 0u;
        return 0;
    }

    g_play_next_ctx = PN_CTX_VALID | (4u << 24) | row;
    return is_otg ? 2 : 1;
}

static int add_playlist_to_otg_preserve_mode(u8 *music_ui, u32 row) {
    if (!music_ui)
        return 0;
    u8 *query = (u8 *)WORD(music_ui, 0x1C);
    u8 *app = query ? (u8 *)WORD(query, 0x00) : 0;
    u8 *otg = query ? (u8 *)WORD(query, 0x48) : 0;
    u8 *src_pl = query ? resolve_playlist_by_row(query, row) : 0;
    if (!app || !otg || !src_pl || src_pl == otg)
        return 0;

    FW_EVAL_SMART_PL(src_pl, 0);

    u8 *lock = (u8 *)WORD(query, 0xA70);
    if (lock)
        FW_DB_LOCK(lock);

    otg = (u8 *)WORD(query, 0x48);
    if (!otg || resolve_playlist_by_row(query, row) != src_pl || src_pl == otg) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    u8 *src_rt = (u8 *)WORD(src_pl, 0x24);
    u8 *otg_rt = (u8 *)WORD(otg, 0x24);
    if (!src_rt || !otg_rt) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    u32 add_count = count_playlist_valid_items(src_pl);
    u32 otg_count = HALF(otg_rt, 0x2E);
    if (add_count == 0u || otg_count + add_count > PLAY_NEXT_MAX_OTG) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    u32 total = HALF(src_rt, 0x2E);
    u8 *first_new = 0;
    u8 *last_new = 0;
    u32 inserted = 0u;
    for (u32 i = 0u; i < total; ++i) {
        u8 *it = FW_ITEM_AT(src_pl, 1u, 0u, i);
        if (!it)
            break;
        if (!playlist_item_valid(it))
            continue;
        u8 *ni = FW_CLONE_ITEM(it, otg, 0, 0u);
        if (!ni) {
            if (first_new)
                rollback_spliced_range(first_new, last_new);
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        if (!first_new)
            first_new = ni;
        last_new = ni;
        ++inserted;
        if (inserted >= add_count)
            break;
    }

    if (inserted == 0u) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    BYTE(app, 0xB46) = 1u;
    if (lock)
        FW_DB_UNLOCK(lock);

    FW_MUSIC_UI_REFRESH(music_ui);
    return 1;
}
#endif

static int execute_queue_op(u8 *music_ui, u32 kind, u32 row, int is_last) {
    if (!music_ui)
        return 0;
    u8 *query = (u8 *)WORD(music_ui, 0x1C);
    if (!query)
        return 0;
    u8 *app = (u8 *)WORD(query, 0x00);
    if (!app)
        return 0;
    u8 *audio = (u8 *)WORD(app, 0x04);
    if (!audio)
        return 0;

    if (KIND_IS_GROUP(kind) && !SELECT_GROUP(music_ui, kind, row))
        return 0;

#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
    u8 *pl_src = 0;
    if (kind == 4u) {
        pl_src = resolve_playlist_by_row(query, row);
        if (!pl_src)
            return 0;
        FW_EVAL_SMART_PL(pl_src, 0);
    }
#endif

    u8 *lock = (u8 *)WORD(query, 0xA70);
    if (lock)
        FW_DB_LOCK(lock);

    u8 *src_item = 0;
    u8 *album_src_pl = 0;
    u32 album_total = 0u;
    u32 album_filter = 0u;
    u32 add_count = 0u;
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
    u32 pl_total = 0u;
#endif

    if (KIND_IS_GROUP(kind)) {
        album_src_pl = FW_QUERY_CUR_PL(query);
        u8 *alb_root = album_src_pl ? (u8 *)WORD(album_src_pl, 0x24) : 0;
        if (!alb_root) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        album_total = HALF(alb_root, 0x2E);
        album_filter = BYTE(query, 0xA78);
        for (u32 i = 0u; i < album_total; ++i) {
            u8 *it = FW_ITEM_AT(album_src_pl, 6u, album_filter, i);
            if (!it)
                break;
            if (album_item_matches(query, album_src_pl, it))
                ++add_count;
        }
        if (add_count == 0u || add_count > PLAY_NEXT_MAX_QUEUE) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
    } else if (kind == 4u) {
        u8 *pl_root = (resolve_playlist_by_row(query, row) == pl_src)
                          ? (u8 *)WORD(pl_src, 0x24)
                          : 0;
        if (!pl_root) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        pl_total = HALF(pl_root, 0x2E);
        add_count = count_playlist_valid_items(pl_src);
        if (add_count == 0u || add_count > PLAY_NEXT_MAX_QUEUE) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
#endif
    } else {
        src_item = resolve_source_item(query, kind, row);
        if (!src_item) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        add_count = 1u;
    }

    u32 transport = WORD(audio, 0x2768);
    u8 *queue = (u8 *)WORD(audio, 0x2A4);
    u8 *cur_item = (u8 *)WORD(audio, 0x2A8);

    if ((transport == 1u || transport == 2u || cur_item != 0) &&
        queue && cur_item &&
        WORD(cur_item, 0x00) == (u32)queue &&
        WORD(queue, 0x24) != 0u) {
        u8 *pre_root = (u8 *)WORD(queue, 0x24);
        if (!pre_root || (u32)HALF(pre_root, 0x2E) + add_count > PLAY_NEXT_MAX_QUEUE) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }

        int detached_otg = 0;
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
        if (queue_is_aliased_playlist(query, queue, pl_src)) {
            queue = play_next_detach_otg_queue(query, audio, queue, cur_item, &cur_item);
            if (!queue) {
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
            detached_otg = 1;
        }
#else
        if (queue == (u8 *)WORD(query, 0x48)) {
            queue = detach_otg_queue(query, audio, queue, cur_item, &cur_item);
            if (!queue) {
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
            detached_otg = 1;
        }
#endif

        u8 *q_root = (u8 *)WORD(queue, 0x24);
        if (!q_root || (u32)HALF(q_root, 0x2E) + add_count > PLAY_NEXT_MAX_QUEUE) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }

        int was_tail = (WORD(q_root, 0x24) == (u32)cur_item);
        int shuf_enabled = (BYTE(queue, 0xE4) & 0x01u) != 0u;
        u32 pre_max_key = 0u;
        if (shuf_enabled) {
            if ((BYTE(queue, 0xE4) & 0x02u) == 0u)
                FW_BUILD_SHUFFLE(queue, cur_item, 0u);
            if (is_last && (BYTE(queue, 0xE4) & 0x03u) == 0x03u) {
                for (u8 *it = (u8 *)WORD(q_root, 0x20); it != 0; it = (u8 *)WORD(it, 0x08)) {
                    u32 k = WORD(it, 0x24);
                    if (k > pre_max_key)
                        pre_max_key = k;
                }
            }
        }

        u32 pos_spec[2];
        pos_spec[0] = (u32)q_root;
        pos_spec[1] = (u32)cur_item;
        u8 *first_new = 0;
        u8 *last_new = 0;
        u32 inserted = 0u;

        if (KIND_IS_GROUP(kind)) {
            for (u32 i = 0u; i < album_total; ++i) {
                u8 *it = FW_ITEM_AT(album_src_pl, 6u, album_filter, i);
                if (!it)
                    break;
                if (!album_item_matches(query, album_src_pl, it))
                    continue;
                u8 *ni = FW_CLONE_ITEM(it, queue, is_last ? 0 : pos_spec, 0u);
                if (!ni) {
                    if (first_new)
                        rollback_spliced_range(first_new, last_new);
                    if (lock)
                        FW_DB_UNLOCK(lock);
                    return 0;
                }
                BYTE(ni, 0x1D) = (u8)(BYTE(ni, 0x1D) | 0x80u);
                if (!first_new)
                    first_new = ni;
                last_new = ni;
                pos_spec[1] = (u32)ni;
                ++inserted;
                if (inserted >= add_count)
                    break;
            }
            if (inserted == 0u) {
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
        } else if (kind == 4u) {
            for (u32 i = 0u; i < pl_total; ++i) {
                u8 *it = FW_ITEM_AT(pl_src, 1u, 0u, i);
                if (!it)
                    break;
                if (!playlist_item_valid(it))
                    continue;
                u8 *ni = FW_CLONE_ITEM(it, queue, is_last ? 0 : pos_spec, 0u);
                if (!ni) {
                    if (first_new)
                        rollback_spliced_range(first_new, last_new);
                    if (lock)
                        FW_DB_UNLOCK(lock);
                    return 0;
                }
                BYTE(ni, 0x1D) = (u8)(BYTE(ni, 0x1D) | 0x80u);
                if (!first_new)
                    first_new = ni;
                last_new = ni;
                pos_spec[1] = (u32)ni;
                ++inserted;
                if (inserted >= add_count)
                    break;
            }
            if (inserted == 0u) {
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
#endif
        } else {
            u8 *ni = FW_CLONE_ITEM(src_item, queue, is_last ? 0 : pos_spec, 0u);
            if (!ni) {
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
            BYTE(ni, 0x1D) = (u8)(BYTE(ni, 0x1D) | 0x80u);
            first_new = ni;
            last_new = ni;
            inserted = 1u;
        }

        if (shuf_enabled && (BYTE(queue, 0xE4) & 0x03u) == 0x03u) {
            u32 cur_key = WORD(cur_item, 0x24);
            if (!is_last) {
                for (u8 *it = (u8 *)WORD(q_root, 0x20); it != 0; it = (u8 *)WORD(it, 0x08)) {
                    if (it == first_new) {
                        it = last_new;
                        continue;
                    }
                    if (WORD(it, 0x24) > cur_key)
                        WORD(it, 0x24) = WORD(it, 0x24) + inserted;
                }
            }
            u32 assign_key = is_last ? pre_max_key : cur_key;
            for (u8 *it = first_new; it != 0; it = (u8 *)WORD(it, 0x08)) {
                ++assign_key;
                WORD(it, 0x24) = assign_key;
                if (it == last_new)
                    break;
            }
            WORD(queue, 0xE0) = WORD(queue, 0xE0) + 1u;
            FW_INVALIDATE_SLOT(queue, 2u);
        }

        BYTE(audio, 0x233) = 0u;
        WORD(audio, 0x29B4) = WORD(audio, 0x29B4) & ~0x300u;
        invalidate_next_prefetch_cond(app, (!is_last || detached_otg || was_tail));

        if (lock)
            FW_DB_UNLOCK(lock);

        FW_PLAYLIST_CHANGED(queue);
        FW_MUSIC_UI_REFRESH(music_ui);
        return 1;
    }

#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
    if (queue_is_aliased_playlist(query, (u8 *)WORD(query, 0x44), 0))
        WORD(query, 0x44) = 0u;
    else
        FW_DESTROY_EPHEM_QUEUE(query);
#else
    FW_DESTROY_EPHEM_QUEUE(query);
#endif
    u8 *new_q = 0;
    if (FW_CREATE_EPHEM_QUEUE(query, &new_q) != 0 || !new_q) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    if (kind == 1u) {
        FW_SET_REPEAT(new_q, 0u);
        FW_SET_SHUFFLE(new_q, 0u);
    } else {
        FW_SET_SHUFFLE(new_q, BYTE(app, 0x20) ? 1u : 0u);
    }

    if (kind == 0u && BYTE(query, 0xAB5) != 0u)
        BYTE(new_q, 0xE5) = (u8)(BYTE(new_q, 0xE5) | 0x80u);

    u8 *first_ins = 0;
    if (KIND_IS_GROUP(kind)) {
        u32 cloned_cnt = 0u;
        for (u32 i = 0u; i < album_total; ++i) {
            u8 *it = FW_ITEM_AT(album_src_pl, 6u, album_filter, i);
            if (!it)
                break;
            if (!album_item_matches(query, album_src_pl, it))
                continue;
            u8 *ni = FW_CLONE_ITEM(it, new_q, 0, 0u);
            if (!ni) {
                FW_DESTROY_PLAYLIST(new_q, 0u);
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
            BYTE(ni, 0x1D) = (u8)(BYTE(ni, 0x1D) | 0x80u);
            if (!first_ins)
                first_ins = ni;
            ++cloned_cnt;
            if (cloned_cnt >= add_count)
                break;
        }
        if (!first_ins) {
            FW_DESTROY_PLAYLIST(new_q, 0u);
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        if ((BYTE(new_q, 0xE4) & 0x01u) != 0u) {
            u8 *new_root = (u8 *)WORD(new_q, 0x24);
            u32 k = 0u;
            if (new_root) {
                for (u8 *it = (u8 *)WORD(new_root, 0x20); it != 0; it = (u8 *)WORD(it, 0x08)) {
                    WORD(it, 0x24) = k;
                    ++k;
                }
                BYTE(new_q, 0xE4) = (u8)(BYTE(new_q, 0xE4) | 0x02u);
                WORD(new_q, 0xE0) = WORD(new_q, 0xE0) + 1u;
                FW_INVALIDATE_SLOT(new_q, 2u);
            }
        }
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
    } else if (kind == 4u) {
        u32 cloned_cnt = 0u;
        for (u32 i = 0u; i < pl_total; ++i) {
            u8 *it = FW_ITEM_AT(pl_src, 1u, 0u, i);
            if (!it)
                break;
            if (!playlist_item_valid(it))
                continue;
            u8 *ni = FW_CLONE_ITEM(it, new_q, 0, 0u);
            if (!ni) {
                FW_DESTROY_PLAYLIST(new_q, 0u);
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
            BYTE(ni, 0x1D) = (u8)(BYTE(ni, 0x1D) | 0x80u);
            if (!first_ins)
                first_ins = ni;
            ++cloned_cnt;
            if (cloned_cnt >= add_count)
                break;
        }
        if (!first_ins) {
            FW_DESTROY_PLAYLIST(new_q, 0u);
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        if ((BYTE(new_q, 0xE4) & 0x01u) != 0u) {
            u8 *new_root = (u8 *)WORD(new_q, 0x24);
            u32 k = 0u;
            if (new_root) {
                for (u8 *it = (u8 *)WORD(new_root, 0x20); it != 0; it = (u8 *)WORD(it, 0x08)) {
                    WORD(it, 0x24) = k;
                    ++k;
                }
                BYTE(new_q, 0xE4) = (u8)(BYTE(new_q, 0xE4) | 0x02u);
                WORD(new_q, 0xE0) = WORD(new_q, 0xE0) + 1u;
                FW_INVALIDATE_SLOT(new_q, 2u);
            }
        }
#endif
    } else {
        first_ins = FW_CLONE_ITEM(src_item, new_q, 0, 0u);
        if (!first_ins) {
            FW_DESTROY_PLAYLIST(new_q, 0u);
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        BYTE(first_ins, 0x1D) = (u8)(BYTE(first_ins, 0x1D) | 0x80u);
    }

    WORD(query, 0x44) = (u32)new_q;
    if (lock)
        FW_DB_UNLOCK(lock);

    if (FW_AUDIO_START_ITEM(audio, first_ins, (kind == 1u) ? 0x101u : 0x01u) != 0) {
        if (lock)
            FW_DB_LOCK(lock);
        FW_DESTROY_EPHEM_QUEUE(query);
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    invalidate_next_prefetch_cond(app, 1);
    FW_AUDIO_NOTIFY_STATE(audio);
    FW_MUSIC_UI_REFRESH(music_ui);
    return 1;
}

#ifdef PLAY_NEXT_WITH_BROWSE_ACTIONS
static u8 *get_master_pl(u8 *query) {
    if (!query || WORD(query, 0xA7C) == 0u || WORD(query, 0xA80) == 0u)
        return 0;
    u8 **bs = (u8 **)WORD(query, 0xA7C);
    return bs[0];
}

static int has_nonblank_utf16(const u16 *s, u32 len) {
    if (!s || len == 0u || len > 255u)
        return 0;
    for (u32 i = 0u; i < len; ++i) {
        u16 ch = s[i];
        if (ch != 0u && ch != 0x0020u && ch != 0x00A0u && ch != 0x0009u)
            return 1;
    }
    return 0;
}

#ifndef PLAY_NEXT_WITH_MEDIA_FILTER
static int track_in_playlist_raw(u8 *pl, u8 *trk) {
    if (!pl || !trk)
        return 0;
    u8 *w = (u8 *)WORD(trk, 0x20);
    u32 hop = 0u;
    while (w && hop < 64u) {
        if ((u8 *)WORD(w, 0x00) == pl && (u8 *)WORD(w, 0x20) == trk)
            return 1;
        w = (u8 *)WORD(w, 0x28);
        ++hop;
    }
    if (hop > 0u && w == 0 && hop < 64u)
        return 0;
    u8 *rt = (u8 *)WORD(pl, 0x24);
    if (!rt)
        return 0;
    u32 total = HALF(rt, 0x2E);
    u32 steps = 0u;
    for (u8 *it = (u8 *)WORD(rt, 0x20); it && steps < total; it = (u8 *)WORD(it, 0x08), ++steps) {
        if ((u8 *)WORD(it, 0x20) == trk)
            return 1;
    }
    return 0;
}
#endif

static int master_music_trk_valid(u8 *query, u8 *m_it) {
    if (!m_it || (BYTE(m_it, 0x1D) & 1u) != 0u)
        return 0;
    u8 *trk = (u8 *)WORD(m_it, 0x20);
    if (!trk || (BYTE(trk, 0xA6) & 0x19u) != 0u)
        return 0;
#ifndef PLAY_NEXT_WITH_MEDIA_FILTER
    u8 *pod_pl = (u8 *)WORD(query, 0x58);
    if (pod_pl && track_in_playlist_raw(pod_pl, trk))
        return 0;
    /* 0x0A6D2C(trk, 0) returns 0 for authorized normal songs and non-zero (-50) for unauthorized .aa. */
    if (FW_IS_AUDIBLE_TRK(trk, 0) != 0)
        return 0;
    u32 path_buf[66];
    if (FW_BUILD_TRK_PATH(trk + 0xB0, (char *)path_buf) == 0 &&
        FW_IS_AUDIOBOOK_PATH((const char *)path_buf) != 0)
        return 0;
#else
    (void)query;
#endif
    return 1;
}

static u8 *track_in_master_library(u8 *query, u8 *pl0, u8 *trk) {
    if (!pl0 || !trk)
        return 0;
    u8 *w = (u8 *)WORD(trk, 0x20);
    u32 hop = 0u;
    while (w && hop < 64u) {
        if ((u8 *)WORD(w, 0x00) == pl0 && (u8 *)WORD(w, 0x20) == trk)
            return master_music_trk_valid(query, w) ? w : 0;
        w = (u8 *)WORD(w, 0x28);
        ++hop;
    }
    if (hop > 0u && w == 0 && hop < 64u)
        return 0;
    u8 *rt = (u8 *)WORD(pl0, 0x24);
    if (!rt)
        return 0;
    u32 total = HALF(rt, 0x2E);
    u32 steps = 0u;
    for (u8 *it = (u8 *)WORD(rt, 0x20); it && steps < total; it = (u8 *)WORD(it, 0x08), ++steps) {
        if ((u8 *)WORD(it, 0x20) == trk)
            return master_music_trk_valid(query, it) ? it : 0;
    }
    return 0;
}

static u8 *find_master_artist_with_album(u8 *query, u8 *pl0, const u16 *art, u32 art_len) {
    u8 *app = (u8 *)WORD(query, 0x00);
    u8 *rt = pl0 ? (u8 *)WORD(pl0, 0x24) : 0;
    if (!app || !rt || !has_nonblank_utf16(art, art_len))
        return 0;
    u32 total = HALF(rt, 0x2E);
    u32 steps = 0u;
    for (u8 *it = (u8 *)WORD(rt, 0x20); it && steps < total; it = (u8 *)WORD(it, 0x08), ++steps) {
        if (!master_music_trk_valid(query, it))
            continue;
        u8 *trk = (u8 *)WORD(it, 0x20);
        u16 *it_art = 0;
        u32 it_art_len = 0u;
        if (FW_TRK_ARTIST_PTR(trk, &it_art, &it_art_len) != 0 ||
            !has_nonblank_utf16(it_art, it_art_len))
            continue;
        if (FW_UTF16_ICMP(app, it_art, it_art_len, art, art_len) != 0)
            continue;
        u16 *it_alb = 0;
        u32 it_alb_len = 0u;
        if (FW_TRK_ALBUM_PTR(trk, &it_alb, &it_alb_len) == 0 &&
            has_nonblank_utf16(it_alb, it_alb_len))
            return it;
    }
    return 0;
}

static int preflight_browse_op(u8 *music_ui, u32 kind, u32 row, int is_album) {
#ifdef PLAY_NEXT_WITH_BROWSE_BACKSTACK
    if (browse_backstack_is_active() != 0)
        return 0;
#endif
    if (!music_ui)
        return 0;
    u8 *query = (u8 *)WORD(music_ui, 0x1C);
    u8 *app = query ? (u8 *)WORD(query, 0x00) : 0;
    u8 *pl0 = get_master_pl(query);
    if (!query || !app || !pl0)
        return 0;

    u8 *lock = (u8 *)WORD(query, 0xA70);
    u8 *m_it = 0;

    if (kind == 3u) {
        if (is_album || row < 1u)
            return 0;
        u16 alb_buf[256];
        if (FW_QUERY_ALBUM_NAME(query, (int)(row - 1u), alb_buf) != 0 ||
            !has_nonblank_utf16(alb_buf + 1, alb_buf[0]))
            return 0;
        if (lock)
            FW_DB_LOCK(lock);
        u8 *src_pl = FW_QUERY_CUR_PL(query);
        u8 *src_rt = src_pl ? (u8 *)WORD(src_pl, 0x24) : 0;
        if (src_rt) {
            u32 total = HALF(src_rt, 0x2E);
            u32 steps = 0u;
            u16 *first_art = 0;
            u32 first_art_len = 0u;
            u32 artist_state = 0u;
            for (u8 *it = (u8 *)WORD(src_rt, 0x20);
                 it && steps < total;
                 it = (u8 *)WORD(it, 0x08), ++steps) {
                if (!album_item_matches(query, src_pl, it))
                    continue;
                u8 *trk = (u8 *)WORD(it, 0x20);
                u16 *it_alb = 0;
                u32 it_alb_len = 0u;
                if (FW_TRK_ALBUM_PTR(trk, &it_alb, &it_alb_len) != 0 ||
                    !has_nonblank_utf16(it_alb, it_alb_len))
                    continue;
                if (FW_UTF16_ICMP(app, it_alb, it_alb_len, alb_buf + 1, alb_buf[0]) != 0)
                    continue;
                u16 *it_art = 0;
                u32 it_art_len = 0u;
                if (FW_TRK_ARTIST_PTR(trk, &it_art, &it_art_len) != 0 ||
                    !has_nonblank_utf16(it_art, it_art_len)) {
                    artist_state = 2u;
                    break;
                }
                if (artist_state == 0u) {
                    first_art = it_art;
                    first_art_len = it_art_len;
                    artist_state = 1u;
                } else if (FW_UTF16_ICMP(app, it_art, it_art_len, first_art, first_art_len) != 0) {
                    artist_state = 2u;
                    break;
                }
            }
            if (artist_state == 1u)
                m_it = find_master_artist_with_album(query, pl0, first_art, first_art_len);
        }
        if (lock)
            FW_DB_UNLOCK(lock);
    } else if (kind == 0u || kind == 2u) {
        if (lock)
            FW_DB_LOCK(lock);
        u8 *src_item = resolve_source_item(query, kind, row);
        u8 *trk = src_item ? (u8 *)WORD(src_item, 0x20) : 0;
        m_it = track_in_master_library(query, pl0, trk);
        if (m_it) {
            if (is_album) {
                u16 *alb = 0;
                u32 alb_len = 0u;
                if (FW_TRK_ALBUM_PTR(trk, &alb, &alb_len) != 0 ||
                    !has_nonblank_utf16(alb, alb_len))
                    m_it = 0;
            } else {
                u16 *art = 0;
                u32 art_len = 0u;
                if (FW_TRK_ARTIST_PTR(trk, &art, &art_len) != 0 ||
                    !has_nonblank_utf16(art, art_len)) {
                    m_it = 0;
                } else {
                    u16 *alb = 0;
                    u32 alb_len = 0u;
                    if (FW_TRK_ALBUM_PTR(trk, &alb, &alb_len) != 0 ||
                        !has_nonblank_utf16(alb, alb_len))
                        m_it = find_master_artist_with_album(query, pl0, art, art_len);
                }
            }
        }
        if (lock)
            FW_DB_UNLOCK(lock);
    } else {
        return 0;
    }

    if (!m_it || ((u32)m_it & 0xC0000003u) != 0u)
        return 0;

    g_play_next_ctx = BA_CTX_RESOLVED | (is_album ? 1u : 0u) | (u32)m_it;
    return 1;
}

static int apply_browse_op(u8 *music_ui) {
    if ((g_play_next_ctx & 0xC0000000u) != BA_CTX_RESOLVED)
        return 0;
    u32 ctx = g_play_next_ctx;
    g_play_next_ctx = 0u;

    int is_album = (int)(ctx & 1u);
    u8 *m_it = (u8 *)(ctx & ~0xC0000003u);
    if (!music_ui || !m_it)
        return 0;
    u8 *query = (u8 *)WORD(music_ui, 0x1C);
    u8 *pl0 = get_master_pl(query);
    if (!query || !pl0)
        return 0;

    u8 *lock = (u8 *)WORD(query, 0xA70);
    if (lock)
        FW_DB_LOCK(lock);

    u16 copy_buf[256];
    u32 tag_len = 0u;
    int valid = 0;
    if ((u8 *)WORD(m_it, 0x00) == pl0 && master_music_trk_valid(query, m_it)) {
        u8 *trk = (u8 *)WORD(m_it, 0x20);
        u16 *tag_ptr = 0;
        int rc = is_album ? FW_TRK_ALBUM_PTR(trk, &tag_ptr, &tag_len)
                          : FW_TRK_ARTIST_PTR(trk, &tag_ptr, &tag_len);
        if (rc == 0 && has_nonblank_utf16(tag_ptr, tag_len)) {
            copy_buf[0] = (u16)tag_len;
            for (u32 i = 0u; i < tag_len; ++i)
                copy_buf[i + 1u] = tag_ptr[i];
            valid = 1;
        }
    }

    if (lock)
        FW_DB_UNLOCK(lock);

#ifdef PLAY_NEXT_WITH_BROWSE_BACKSTACK
    if (!valid || browse_backstack_is_active() != 0)
        return 0;
    bb_capture_before_browse(music_ui);
    if (FW_QUERY_RESET(query, 0) != 0) {
        bb_discard_snap();
        return 0;
    }
#else
    if (!valid || FW_QUERY_RESET(query, 0) != 0)
        return 0;
#endif

    FW_MUSIC_SET_SORT_CTX(music_ui, 3);
    u16 *filter = (u16 *)(query + (is_album ? 0x670u : 0x270u));
    for (u32 i = 0u; i <= tag_len; ++i)
        filter[i] = copy_buf[i];
    for (u32 offset = 0x1500u; offset <= 0x1510u; offset += 4u)
        WORD(music_ui, offset) = (u32)-1;
    for (u32 offset = 0x1824u; offset <= 0x1838u; offset += 4u)
        WORD(music_ui, offset) = (u32)-1;
    BYTE(music_ui, 0x18A4) = 0u;
    BYTE(music_ui, 0x18A5) = is_album ? 9u : 5u;
#ifdef PLAY_NEXT_WITH_BROWSE_BACKSTACK
    bb_reset_dest_list(is_album ? 0x260Eu : 0x260Fu);
#endif
    return 1;
}
#endif

int play_next_dispatch(u8 *music_ui, int op) {
    if (op >= -1) {
        /* Stock Hold-Center "add to On-The-Go" (every list that kept it): refused while
         * Settings -> On-The-Go is Off (prefs[0xB39] bit 2), so nothing is added or flashed.
         */
        u8 *otg_query = music_ui ? (u8 *)WORD(music_ui, 0x1C) : 0;
        u8 *otg_prefs = otg_query ? (u8 *)WORD(otg_query, 0x00) : 0;
        if (otg_prefs && (BYTE(otg_prefs, 0xB39) & 4u) != 0u)
            return 0;
        return FW_ADD_OTG_SONG(music_ui, op);
    }

#ifdef PLAY_NEXT_WITH_UP_NEXT
    if ((op <= -9 && op >= -15) || op == UN_OP_SAVE_OTG || op == UN_OP_LEAVE)
        return up_next_dispatch(music_ui, op);
#endif

#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
    if ((u32)op >= 0xFB800001u && (u32)op <= 0xFC000000u)
        return stage_playlist_op(music_ui, 0xFC000000u - (u32)op);
    if ((u32)op >= 0xFB000001u && (u32)op <= 0xFB800000u) {   /* artist row */
        u32 arow = 0xFB800000u - (u32)op;
        u8 *aquery = music_ui ? (u8 *)WORD(music_ui, 0x1C) : 0;
        if (!aquery || arow < 1u || (arow - 1u) >= FW_QUERY_ARTIST_COUNT(aquery)) {
            g_play_next_ctx = 0u;
            return 0;
        }
        g_play_next_ctx = PN_CTX_VALID | (5u << 24) | arow;
        return 1;
    }
#endif

    if (op <= -16) {
        u32 packed = (u32)(-16 - op);
        u32 kind = packed & 3u;
        u32 row = packed >> 2;
        u8 *query = music_ui ? (u8 *)WORD(music_ui, 0x1C) : 0;
        if (!music_ui || !query ||
            row > 0x007FFFFFu ||
            (kind == 2u && FW_OTG_ROW_VALID(music_ui, (int)row) == 0) ||
            (kind == 3u && (row < 1u || (row - 1u) >= FW_QUERY_ALBUM_COUNT(query)))) {
            g_play_next_ctx = 0u;
            return 0;
        }
#ifdef PLAY_NEXT_WITH_BROWSE_ACTIONS
        if (kind == 0u) {
            u8 *cur_pl = FW_QUERY_CUR_PL(query);
            if (!cur_pl) {
                g_play_next_ctx = 0u;
                return 0;
            }
            g_play_next_ctx = PN_CTX_VALID | row;
            if (BYTE(query, 0xAB5) != 0u ||
                cur_pl == (u8 *)WORD(query, 0x58) ||
                (BYTE(cur_pl, 0xE5) & 0x80u) != 0u
#ifdef PLAY_NEXT_WITH_BROWSE_BACKSTACK
                || browse_backstack_is_active() != 0
#endif
            )
                return 1;
            return 2;
        }
#endif
        g_play_next_ctx = PN_CTX_VALID | (kind << 24) | row;
#if defined(PLAY_NEXT_WITH_BROWSE_ACTIONS) && defined(PLAY_NEXT_WITH_BROWSE_BACKSTACK)
        if (kind == 3u && browse_backstack_is_active() != 0)
            return 2;
#endif
        return 1;
    }

#ifdef PLAY_NEXT_WITH_BROWSE_ACTIONS
    if (op == -6 || op == -7) {
        if ((g_play_next_ctx & PN_CTX_VALID) == 0u)
            return 0;
        u32 ctx = g_play_next_ctx;
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
        u32 kind = (ctx >> 24) & 7u;
#else
        u32 kind = (ctx >> 24) & 3u;
#endif
        u32 row = ctx & 0x007FFFFFu;
        return preflight_browse_op(music_ui, kind, row, (op == -6) ? 1 : 0);
    }

    if (op == -8)
        return apply_browse_op(music_ui);
#endif

    if (op == -2 || op == -3 || op == -4 || op == -5) {
        if ((g_play_next_ctx & PN_CTX_VALID) == 0u)
            return 0;
        u32 ctx = g_play_next_ctx;
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
        u32 kind = (ctx >> 24) & 7u;
#else
        u32 kind = (ctx >> 24) & 3u;
#endif
        u32 row = ctx & 0x007FFFFFu;
        int rc = 0;
        if (op == -2) {
            rc = execute_queue_op(music_ui, kind, row, 0);
        } else if (op == -5) {
            rc = execute_queue_op(music_ui, kind, row, 1);
        } else if (op == -3) {
            if (kind == 0u)
                rc = FW_ADD_OTG_SONG(music_ui, (int)row);
            else if (kind == 1u)
                rc = FW_ADD_OTG_AUDIOBOOK(music_ui, (int)row);
            else if (KIND_IS_GROUP(kind) && SELECT_GROUP(music_ui, kind, row))
                rc = FW_ADD_OTG_SONG(music_ui, -1);
#ifdef PLAY_NEXT_WITH_PLAYLIST_ACTIONS
            else if (kind == 4u)
                rc = add_playlist_to_otg_preserve_mode(music_ui, row);
#endif
        } else {
            if (kind == 2u)
                rc = FW_REMOVE_OTG_ROW(music_ui, (int)row);
        }
        if (rc != 0) {
            g_play_next_ctx = 0u;
            return 1;
        }
        return 0;
    }

    return 0;
}
#else
static int execute_play_next(u8 *music_ui, u32 kind, u32 row) {
    if (!music_ui)
        return 0;
    u8 *query = (u8 *)WORD(music_ui, 0x1C);
    if (!query)
        return 0;
    u8 *app = (u8 *)WORD(query, 0x00);
    if (!app)
        return 0;
    u8 *audio = (u8 *)WORD(app, 0x04);
    if (!audio)
        return 0;
    u8 *lock = (u8 *)WORD(query, 0xA70);

    if (lock)
        FW_DB_LOCK(lock);

    u8 *src_item = resolve_source_item(query, kind, row);
    if (!src_item) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    u32 transport = WORD(audio, 0x2768);
    u8 *queue = (u8 *)WORD(audio, 0x2A4);
    u8 *cur_item = (u8 *)WORD(audio, 0x2A8);

    if ((transport == 1u || transport == 2u || cur_item != 0) &&
        queue && cur_item &&
        WORD(cur_item, 0x00) == (u32)queue &&
        WORD(queue, 0x24) != 0u) {
        if (queue == (u8 *)WORD(query, 0x48)) {
            queue = detach_otg_queue(query, audio, queue, cur_item, &cur_item);
            if (!queue) {
                if (lock)
                    FW_DB_UNLOCK(lock);
                return 0;
            }
        }

        u8 *q_root = (u8 *)WORD(queue, 0x24);
        if (!q_root || HALF(q_root, 0x2E) >= PLAY_NEXT_MAX_QUEUE) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }

        u32 pos_spec[2];
        pos_spec[0] = (u32)q_root;
        pos_spec[1] = (u32)cur_item;
        u8 *new_item = FW_CLONE_ITEM(src_item, queue, pos_spec, 0u);
        if (!new_item) {
            if (lock)
                FW_DB_UNLOCK(lock);
            return 0;
        }
        BYTE(new_item, 0x1D) = (u8)(BYTE(new_item, 0x1D) | 0x80u);

        if ((BYTE(queue, 0xE4) & 0x01u) != 0u) {
            if ((BYTE(queue, 0xE4) & 0x02u) == 0u)
                FW_BUILD_SHUFFLE(queue, cur_item, 0u);
            if ((BYTE(queue, 0xE4) & 0x03u) == 0x03u) {
                u32 cur_key = WORD(cur_item, 0x24);
                for (u8 *it = (u8 *)WORD(q_root, 0x20); it != 0; it = (u8 *)WORD(it, 0x08)) {
                    if (it != new_item && WORD(it, 0x24) > cur_key)
                        WORD(it, 0x24) = WORD(it, 0x24) + 1u;
                }
                WORD(new_item, 0x24) = cur_key + 1u;
                WORD(queue, 0xE0) = WORD(queue, 0xE0) + 1u;
                FW_INVALIDATE_SLOT(queue, 2u);
            }
        }

        BYTE(audio, 0x233) = 0u;
        WORD(audio, 0x29B4) = WORD(audio, 0x29B4) & ~0x300u;
        invalidate_next_prefetch(app);

        if (lock)
            FW_DB_UNLOCK(lock);

        FW_PLAYLIST_CHANGED(queue);
        FW_MUSIC_UI_REFRESH(music_ui);
        return 1;
    }

    FW_DESTROY_EPHEM_QUEUE(query);
    u8 *new_q = 0;
    if (FW_CREATE_EPHEM_QUEUE(query, &new_q) != 0 || !new_q) {
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    if (kind == 1u) {
        FW_SET_REPEAT(new_q, 0u);
        FW_SET_SHUFFLE(new_q, 0u);
    } else {
        FW_SET_SHUFFLE(new_q, BYTE(app, 0x20) ? 1u : 0u);
    }

    if (kind == 0u && BYTE(query, 0xAB5) != 0u)
        BYTE(new_q, 0xE5) = (u8)(BYTE(new_q, 0xE5) | 0x80u);

    u8 *ins = FW_CLONE_ITEM(src_item, new_q, 0, 0u);
    if (!ins) {
        FW_DESTROY_PLAYLIST(new_q, 0u);
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }
    BYTE(ins, 0x1D) = (u8)(BYTE(ins, 0x1D) | 0x80u);

    WORD(query, 0x44) = (u32)new_q;
    if (lock)
        FW_DB_UNLOCK(lock);

    if (FW_AUDIO_START_ITEM(audio, ins, (kind == 1u) ? 0x101u : 0x01u) != 0) {
        if (lock)
            FW_DB_LOCK(lock);
        FW_DESTROY_EPHEM_QUEUE(query);
        if (lock)
            FW_DB_UNLOCK(lock);
        return 0;
    }

    invalidate_next_prefetch(app);
    FW_AUDIO_NOTIFY_STATE(audio);
    FW_MUSIC_UI_REFRESH(music_ui);
    return 1;
}

int play_next_dispatch(u8 *music_ui, int op) {
    if (op >= -1) {
        /* Stock Hold-Center "add to On-The-Go" (every list that kept it): refused while
         * Settings -> On-The-Go is Off (prefs[0xB39] bit 2), so nothing is added or flashed.
         */
        u8 *otg_query = music_ui ? (u8 *)WORD(music_ui, 0x1C) : 0;
        u8 *otg_prefs = otg_query ? (u8 *)WORD(otg_query, 0x00) : 0;
        if (otg_prefs && (BYTE(otg_prefs, 0xB39) & 4u) != 0u)
            return 0;
        return FW_ADD_OTG_SONG(music_ui, op);
    }

#ifdef PLAY_NEXT_WITH_UP_NEXT
    if ((op <= -9 && op >= -15) || op == UN_OP_SAVE_OTG || op == UN_OP_LEAVE)
        return up_next_dispatch(music_ui, op);
#endif

    if (op <= -16) {
        u32 packed = (u32)(-16 - op);
        u32 kind = packed & 3u;
        u32 row = packed >> 2;
        if (!music_ui || WORD(music_ui, 0x1C) == 0u ||
            kind > 2u || row > 0x007FFFFFu ||
            (kind == 2u && FW_OTG_ROW_VALID(music_ui, (int)row) == 0)) {
            g_play_next_ctx = 0u;
            return 0;
        }
        g_play_next_ctx = PN_CTX_VALID | (kind << 24) | row;
        return 1;
    }

    if (op == -2 || op == -3 || op == -4) {
        if ((g_play_next_ctx & PN_CTX_VALID) == 0u)
            return 0;
        u32 ctx = g_play_next_ctx;
        u32 kind = (ctx >> 24) & 3u;
        u32 row = ctx & 0x007FFFFFu;
        int rc = 0;
        if (op == -2) {
            rc = execute_play_next(music_ui, kind, row);
        } else if (op == -3) {
            if (kind == 0u)
                rc = FW_ADD_OTG_SONG(music_ui, (int)row);
            else if (kind == 1u)
                rc = FW_ADD_OTG_AUDIOBOOK(music_ui, (int)row);
        } else {
            if (kind == 2u)
                rc = FW_REMOVE_OTG_ROW(music_ui, (int)row);
        }
        if (rc != 0) {
            g_play_next_ctx = 0u;
            return 1;
        }
        return 0;
    }

    return 0;
}
#endif
