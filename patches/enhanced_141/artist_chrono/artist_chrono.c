/* Chronological ("Year+" / "Year-") Artist Albums & "All"-Track Ordering (prefs[0xB3C])
 * for iPod Mini 2G (Pixo OS 1.4.1).
 *   prefs[0xB3C] == 0: Title (stock Pixo alphabetical order)
 *   prefs[0xB3C] == 1: Year+ (ascending release year, undated year == 0 at end)
 *   prefs[0xB3C] == 2: Year- (descending release year, undated year == 0 at end)
 * Zero .data, zero .rodata, zero .bss, zero compiler-synthesized memcpy/memset.
 */
#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define WORD(p, o) (*(volatile u32 *)((u8 *)(p) + (o)))
#define HALF(p, o) (*(volatile u16 *)((u8 *)(p) + (o)))
#define BYTE(p, o) (*(volatile u8 *)((u8 *)(p) + (o)))
#define CALL(a, t) ((t)(a))

#define FW_DB_LOCK                 CALL(FW_A_00093A78, void (*)(u8 *))
#define FW_DB_UNLOCK_RET           CALL(FW_A_000D8170, int (*)(u8 *))
#define FW_DB_MALLOC               CALL(FW_A_000966CC, void *(*)(u32))
#define FW_DB_FREE                 CALL(FW_A_000964E8, void (*)(void *))
#define FW_ITEM_AT                 CALL(FW_A_0006B614, u8 *(*)(u8 *, u32, u32, u32))
#define FW_ITEM_AT_ALL             CALL(FW_A_0006B6C0, u8 *(*)(u8 *, u32, u32, u32))
#define FW_QUERY_ITEM_MATCHES      CALL(FW_A_0004C5EC, int (*)(u8 *, u8 *))
#define FW_CLONE_ITEM              CALL(FW_A_00046FAC, u8 *(*)(u8 *, u8 *, u32 *, u32))
#define FW_TRK_ALBUM_PTR           CALL(FW_A_00074ADC, int (*)(u8 *, u16 **, u32 *))
#define FW_UTF16_ICMP              CALL(FW_A_00040CDC, int (*)(u8 *, const u16 *, u32, const u16 *, u32))
#define FW_IS_AUDIBLE_TRK          CALL(FW_A_000A6D2C, int (*)(u8 *, int))
#define FW_ITEM_GET_TRK            CALL(FW_A_0006EB24, u8 *(*)(u8 *))
#define FW_BUILD_TRK_PATH          CALL(FW_A_000D57E8, int (*)(u8 *, char *))
#define FW_IS_AUDIOBOOK_PATH       CALL(FW_A_0008CF08, int (*)(const char *))
#define FW_PREFS_MARK_DIRTY        CALL(FW_A_000992B0, void (*)(u8 *))
#define FW_GET_OWNER               CALL(FW_A_0006D27C, u8 *(*)(void))
#define FW_QUERY_INVALIDATE_ALBUMS CALL(FW_A_0008C380, void (*)(u8 *))
#define FW_QUERY_INVALIDATE_SONGS  CALL(FW_A_0008C4FC, void (*)(u8 *))


#ifdef ARTIST_CHRONO_WITH_LETTERS_SCROLL
extern void letters_close(void *list, void *s, u32 repaint);
#endif

static u8 *get_master_pl(u8 *query) {
    if (!query || WORD(query, 0xA7Cu) == 0u || WORD(query, 0xA80u) == 0u)
        return (u8 *)0;
    u8 **bs = (u8 **)WORD(query, 0xA7Cu);
    return bs[0];
}

static u32 artist_chrono_mode(u8 *query) {
    u8 *prefs;
    u16 art_len;
    u32 raw;
    if (!query)
        return 0u;
    prefs = (u8 *)WORD(query, 0x00u);
    if (!prefs)
        return 0u;
    raw = prefs[0xB3Cu];
    if (raw != 1u && raw != 2u)
        return 0u;
    if (WORD(query, 0x40u) != 0u || BYTE(query, 0xAB5u) != 0u)
        return 0u;
    art_len = HALF(query, 0x270u);
    /* Music -> Compilations uses a sentinel artist filter; keep it alphabetical. */
    if (art_len == 1u && HALF(query, 0x272u) == 0xFFFFu)
        return 0u;
    return (art_len != 0u && art_len <= 255u) ? raw : 0u;
}

int artist_chrono_is_all_songs(u8 *query, u8 *src_pl, u32 sort_order) {
    if (sort_order != 6u || !src_pl)
        return 0;
    if (artist_chrono_mode(query) == 0u)
        return 0;
    if (HALF(query, 0x670u) != 0u)
        return 0;
    return (src_pl == get_master_pl(query)) ? 1 : 0;
}

static u16 merge_year(u16 cur, u16 cand) {
    if (cand == 0u)
        return cur;
    return (cur == 0u || cand < cur) ? cand : cur;
}

static int year_before(u16 a, u16 b, u32 mode) {
    if (a == 0u)
        return 0;
    if (b == 0u)
        return 1;
    return (mode == 1u) ? (a < b) : (a > b);
}

static int item_matches_cached(u8 *query, u8 *it) {
    u8 c = BYTE(it, 0x1Cu);
    if (c == 1u)
        return 1;
    if (c == 2u)
        return 0;
    return FW_QUERY_ITEM_MATCHES(query, it) ? 1 : 0;
}

void artist_chrono_sort_album_index(u8 *query, u8 *src_pl, u32 *album_ids, u32 count) {
    u16 stack_years[128];
    u16 *years = stack_years;
    u16 *heap_years = (u16 *)0;
    u8 *root;
    u32 total;
    u32 cur_k = 0u;
    u32 next_k = 0u;
    int have_cur = 0;
    u32 mode = artist_chrono_mode(query);

    if (!album_ids || count <= 1u || !src_pl || mode == 0u)
        return;
    if (src_pl != get_master_pl(query))
        return;
    root = (u8 *)WORD(src_pl, 0x24u);
    if (!root)
        return;

    if (count > 128u) {
        heap_years = (u16 *)FW_DB_MALLOC(count * 2u);
        if (!heap_years)
            return;
        years = heap_years;
    }
    for (u32 k = 0u; k < count; ++k)
        years[k] = 0u;

    total = (u32)HALF(root, 0x2Eu) + (u32)HALF(root, 0x2Cu);
    for (u32 i = 0u; i < total; ++i) {
        u8 *it = FW_ITEM_AT_ALL(src_pl, 6u, 0u, i);
        if (!it || !item_matches_cached(query, it))
            continue;
        u8 *trk = (u8 *)WORD(it, 0x20u);
        if (!trk)
            continue;
        u16 *alb_ptr = (u16 *)0;
        u32 alb_len = 0u;
        if (FW_TRK_ALBUM_PTR(trk, &alb_ptr, &alb_len) != 0 || alb_len == 0u)
            continue;
        if (next_k < count && WORD(trk, 0x30u) == album_ids[next_k]) {
            cur_k = next_k++;
            have_cur = 1;
        }
        if (have_cur)
            years[cur_k] = merge_year(years[cur_k], HALF(trk, 0x7Au));
    }

    for (u32 i = 1u; i < count; ++i) {
        u16 y = years[i];
        u32 id = album_ids[i];
        u32 j = i;
        while (j > 0u) {
            if (!year_before(y, years[j - 1u], mode))
                break;
            years[j] = years[j - 1u];
            album_ids[j] = album_ids[j - 1u];
            --j;
        }
        years[j] = y;
        album_ids[j] = id;
    }

    if (heap_years)
        FW_DB_FREE(heap_years);

#ifdef ARTIST_CHRONO_WITH_LETTERS_SCROLL
    ((u8 *)album_ids)[count * 4u] = 0u;
#endif
}

static void reverse_ptrs(u8 **arr, u32 lo, u32 hi) {
    if (hi <= lo + 1u)
        return;
    --hi;
    while (lo < hi) {
        u8 *tmp = arr[lo];
        arr[lo] = arr[hi];
        arr[hi] = tmp;
        ++lo;
        --hi;
    }
}

static int push_run(u32 **runs_ptr, u32 **heap_runs_ptr, u32 *cap_ptr,
                    u32 *num_runs_ptr, u32 start, u32 len, u16 year) {
    u32 num = *num_runs_ptr;
    u32 cap = *cap_ptr;
    if (num >= cap) {
        u32 new_cap = cap * 2u;
        u32 *nr = (u32 *)FW_DB_MALLOC(new_cap * 8u);
        if (!nr)
            return 0;
        u32 *old = *runs_ptr;
        for (u32 k = 0u; k < num * 2u; ++k)
            nr[k] = old[k];
        if (*heap_runs_ptr)
            FW_DB_FREE(*heap_runs_ptr);
        *heap_runs_ptr = nr;
        *runs_ptr = nr;
        *cap_ptr = new_cap;
    }
    (*runs_ptr)[2u * num] = (start & 0xFFFFu) | ((len & 0xFFFFu) << 16);
    (*runs_ptr)[2u * num + 1u] = (u32)year;
    *num_runs_ptr = num + 1u;
    return 1;
}

static void sort_items_chrono(u8 *query, u8 **items, u32 count) {
    u32 stack_runs[128];
    u32 *runs = stack_runs;
    u32 *heap_runs = (u32 *)0;
    u32 cap = 64u;
    u32 num_runs = 0u;
    u8 *app = (u8 *)WORD(query, 0x00u);
    u32 mode = artist_chrono_mode(query);

    u32 cur_start = 0u;
    u32 cur_len = 0u;
    u16 cur_year = 0u;
    u32 cur_alb_id = 0u;
    u16 *cur_alb_ptr = (u16 *)0;
    u32 cur_alb_len = 0u;
    int cur_has_alb = 0;

    if (!items || count <= 1u || mode == 0u)
        return;

    for (u32 i = 0u; i < count; ++i) {
        u8 *it = items[i];
        u8 *trk = it ? (u8 *)WORD(it, 0x20u) : (u8 *)0;
        u16 *alb_ptr = (u16 *)0;
        u32 alb_len = 0u;
        int has_alb = (trk && FW_TRK_ALBUM_PTR(trk, &alb_ptr, &alb_len) == 0 && alb_len > 0u) ? 1 : 0;
        u32 alb_id = (has_alb && trk) ? WORD(trk, 0x30u) : 0u;
        u16 trk_year = (has_alb && trk) ? HALF(trk, 0x7Au) : 0u;

        int same_run = 0;
        if (cur_len > 0u) {
            if (!has_alb && !cur_has_alb) {
                same_run = 1;
            } else if (has_alb && cur_has_alb) {
                if (alb_id == cur_alb_id) {
                    same_run = 1;
                } else if (alb_len == cur_alb_len && app &&
                           FW_UTF16_ICMP(app, cur_alb_ptr, cur_alb_len, alb_ptr, alb_len) == 0) {
                    same_run = 1;
                }
            }
        }

        if (same_run) {
            ++cur_len;
            if (has_alb)
                cur_year = merge_year(cur_year, trk_year);
        } else {
            if (cur_len > 0u) {
                if (!push_run(&runs, &heap_runs, &cap, &num_runs, cur_start, cur_len, cur_year)) {
                    if (heap_runs)
                        FW_DB_FREE(heap_runs);
                    return;
                }
            }
            cur_start = i;
            cur_len = 1u;
            cur_year = has_alb ? trk_year : 0u;
            cur_alb_id = alb_id;
            cur_alb_ptr = alb_ptr;
            cur_alb_len = alb_len;
            cur_has_alb = has_alb;
        }
    }

    if (cur_len > 0u) {
        if (!push_run(&runs, &heap_runs, &cap, &num_runs, cur_start, cur_len, cur_year)) {
            if (heap_runs)
                FW_DB_FREE(heap_runs);
            return;
        }
    }

    for (u32 i = 1u; i < num_runs; ++i) {
        u32 r_pack = runs[2u * i];
        u16 r_year = (u16)runs[2u * i + 1u];
        u32 j = i;
        while (j > 0u) {
            u16 py = (u16)runs[2u * (j - 1u) + 1u];
            if (!year_before(r_year, py, mode))
                break;
            --j;
        }
        if (j < i) {
            u32 dst = runs[2u * j] & 0xFFFFu;
            u32 r_start = r_pack & 0xFFFFu;
            u32 r_len = r_pack >> 16;
            u32 r_end = r_start + r_len;
            reverse_ptrs(items, dst, r_start);
            reverse_ptrs(items, r_start, r_end);
            reverse_ptrs(items, dst, r_end);
            for (u32 k = i; k > j; --k) {
                u32 prev_pack = runs[2u * (k - 1u)];
                u32 prev_start = (prev_pack & 0xFFFFu) + r_len;
                u32 prev_len = prev_pack >> 16;
                runs[2u * k] = (prev_start & 0xFFFFu) | (prev_len << 16);
                runs[2u * k + 1u] = runs[2u * (k - 1u) + 1u];
            }
            runs[2u * j] = (dst & 0xFFFFu) | (r_len << 16);
            runs[2u * j + 1u] = (u32)r_year;
        }
    }

    if (heap_runs)
        FW_DB_FREE(heap_runs);
}

void artist_chrono_sort_songs_index(u8 *query, u8 *src_pl, u8 **items, u32 count) {
    if (!items || count <= 1u)
        return;
    if (!artist_chrono_is_all_songs(query, src_pl, 6u))
        return;
    sort_items_chrono(query, items, count);
}

static int copy_matching_item_ok(u8 *query, u8 *src_pl, u8 *it) {
    if (!it)
        return 0;
    if (BYTE(query, 0xAB4u) == 1u) {
        u8 *trk = (u8 *)WORD(it, 0x20u);
        if (FW_IS_AUDIBLE_TRK(trk, 0) == 0) {
            u8 *t2 = FW_ITEM_GET_TRK(it);
            if (!t2)
                return 0;
            u32 path_buf[66];
            ((u8 *)path_buf)[0] = 0u;
            if ((FW_BUILD_TRK_PATH(t2 + 0xB0u, (char *)path_buf) == 0 &&
                 FW_IS_AUDIOBOOK_PATH((const char *)path_buf) != 0) ||
                (BYTE(t2, 0xA6u) & 2u) != 0u)
                return 0;
        }
    }
    if ((u8 *)WORD(query, 0x50u) == src_pl) {
        u8 *trk = (u8 *)WORD(it, 0x20u);
        if (trk && (BYTE(trk, 0xA6u) & 1u) != 0u)
            return 0;
    }
    if (!FW_QUERY_ITEM_MATCHES(query, it))
        return 0;
    return 1;
}

static int push_item(u8 ***items_ptr, u8 ***heap_items_ptr, u32 *cap_ptr,
                     u32 *count_ptr, u32 max_cap, u8 *it) {
    u32 n = *count_ptr;
    u32 cap = *cap_ptr;
    if (n >= cap) {
        u32 new_cap = cap * 2u;
        if (max_cap > 0u && new_cap > max_cap)
            new_cap = max_cap;
        if (new_cap <= n)
            new_cap = n + 1u;
        u8 **ni = (u8 **)FW_DB_MALLOC(new_cap * 4u);
        if (!ni)
            return 0;
        u8 **old = *items_ptr;
        for (u32 k = 0u; k < n; ++k)
            ni[k] = old[k];
        if (*heap_items_ptr)
            FW_DB_FREE(*heap_items_ptr);
        *heap_items_ptr = ni;
        *items_ptr = ni;
        *cap_ptr = new_cap;
    }
    (*items_ptr)[n] = it;
    *count_ptr = n + 1u;
    return 1;
}

int artist_chrono_copy_matching(u8 *query, u8 *src_pl, u32 filter_flag,
                                u8 *dst_pl, int *out_ret) {
    u8 *stack_items[128];
    u8 **items = stack_items;
    u8 **heap_items = (u8 **)0;
    u32 cap = 128u;
    u32 n = 0u;
    u8 *lock;
    u8 *root;
    u32 total;

    if (!dst_pl || !artist_chrono_is_all_songs(query, src_pl, 6u))
        return 0;

    lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);

    root = (u8 *)WORD(src_pl, 0x24u);
    total = root ? (u32)HALF(root, 0x2Eu) : 0u;

    for (u32 i = 0u; i < total; ++i) {
        u8 *it = FW_ITEM_AT(src_pl, 6u, filter_flag, i);
        if (!it)
            continue;
        if (!copy_matching_item_ok(query, src_pl, it))
            continue;
        if (!push_item(&items, &heap_items, &cap, &n, total, it)) {
            if (heap_items)
                FW_DB_FREE(heap_items);
            if (lock)
                FW_DB_UNLOCK_RET(lock);
            return 0;
        }
    }

    if (n > 1u)
        sort_items_chrono(query, items, n);

    for (u32 k = 0u; k < n; ++k)
        FW_CLONE_ITEM(items[k], dst_pl, (u32 *)0, 0u);

    if (heap_items)
        FW_DB_FREE(heap_items);

    *out_ret = lock ? FW_DB_UNLOCK_RET(lock) : 0;
    return 1;
}

static u8 *artist_chrono_nth_song_locked(u8 *query, u8 *src_pl, u32 filter_flag,
                                         u32 n, int *out_oom) {
    u8 *stack_items[128];
    u8 **items = stack_items;
    u8 **heap_items = (u8 **)0;
    u32 cap = 128u;
    u32 cnt = 0u;
    u8 *root;
    u32 total;
    u8 *res;

    *out_oom = 0;
    if (filter_flag == (u32)BYTE(query, 0xA78u) && WORD(query, 0xAACu) != 0u) {
        u32 cached_cnt = WORD(query, 0xAB0u);
        u8 **cached = (u8 **)WORD(query, 0xAACu);
        return (n < cached_cnt) ? cached[n] : (u8 *)0;
    }

    root = (u8 *)WORD(src_pl, 0x24u);
    total = root ? (u32)HALF(root, 0x2Eu) : 0u;
    for (u32 i = 0u; i < total; ++i) {
        u8 *it = FW_ITEM_AT(src_pl, 6u, filter_flag, i);
        if (!it)
            break;
        if (!FW_QUERY_ITEM_MATCHES(query, it))
            continue;
        if (!push_item(&items, &heap_items, &cap, &cnt, total, it)) {
            if (heap_items)
                FW_DB_FREE(heap_items);
            *out_oom = 1;
            return (u8 *)0;
        }
    }

    if (cnt > 1u)
        sort_items_chrono(query, items, cnt);

    res = (n < cnt) ? items[n] : (u8 *)0;
    if (heap_items)
        FW_DB_FREE(heap_items);
    return res;
}

u8 *artist_chrono_nth_song(u8 *query, u8 *src_pl, u32 filter_flag, u32 n) {
    int oom = 0;
    u8 *it;
    if (!artist_chrono_is_all_songs(query, src_pl, 6u))
        return (u8 *)0;
    it = artist_chrono_nth_song_locked(query, src_pl, filter_flag, n, &oom);
    if (oom || !it)
        return (u8 *)0;
    return ((BYTE(it, 0x1Du) & 1u) == 0u && WORD(it, 0x20u) != 0u) ? it : (u8 *)0;
}

int artist_chrono_copy_nth(u8 *query, u8 *src_pl, u32 n, u32 filter_flag,
                           u8 *dst_pl, int *out_ret) {
    u8 *lock;
    int oom = 0;
    u8 *it;

    if (!dst_pl || !artist_chrono_is_all_songs(query, src_pl, 6u))
        return 0;

    lock = (u8 *)WORD(query, 0xA70u);
    if (lock)
        FW_DB_LOCK(lock);

    it = artist_chrono_nth_song_locked(query, src_pl, filter_flag, n, &oom);
    if (oom) {
        if (lock)
            FW_DB_UNLOCK_RET(lock);
        return 0;
    }

    if (it)
        FW_CLONE_ITEM(it, dst_pl, (u32 *)0, 0u);

    *out_ret = lock ? FW_DB_UNLOCK_RET(lock) : 0;
    return 1;
}

static void notify_settings_prop(u8 *settings, u32 prop) {
    u32 vt = WORD(settings, 0u);
    if (!vt)
        return;
    u32 rel = WORD(vt, 0x48u);
    CALL(vt + rel, void (*)(u8 *, u32, u32))(settings, 0x2A2A2A2Au, prop);
}

u32 artist_chrono_set(u8 *settings, u32 tag, const u16 *value) {
    u8 *bridge;
    u8 *prefs;
    u32 raw;
    u32 cur;
    u32 next;
    u32 v;

    if (!settings || tag != 0x70724944u || !value)
        return 0u;
    bridge = (u8 *)WORD(settings, 0x58u);
    prefs = bridge ? (u8 *)WORD(bridge, 0x00u) : (u8 *)0;
    if (!prefs)
        return 0u;

    raw = prefs[0xB3Cu];
    cur = (raw <= 2u) ? raw : 0u;
    v = *value;
    if (v == 0x283Fu) {
        next = (cur < 2u) ? (cur + 1u) : 0u;
    } else if (v == 0x61F1u) {
        next = 0u;
    } else if (v == 0x61F2u) {
        next = 1u;
    } else if (v == 0x61FCu) {
        next = 2u;
    } else {
        return 0u;
    }

    if (raw != next) {
        u8 *owner;
        u8 *ui;
        u8 *query;
        prefs[0xB3Cu] = (u8)next;
        FW_PREFS_MARK_DIRTY(prefs);
        notify_settings_prop(settings, 0x61F0u);
        owner = FW_GET_OWNER();
        ui = owner ? (u8 *)WORD(owner, 0x18u) : (u8 *)0;
        query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
        if (query) {
            FW_QUERY_INVALIDATE_ALBUMS(query);
            FW_QUERY_INVALIDATE_SONGS(query);
        }
    }
    return 1u;
}

#ifdef ARTIST_CHRONO_WITH_LETTERS_SCROLL
u32 artist_chrono_should_bypass_letters(u8 *list) {
    u8 *model;
    u8 *ui;
    u8 *query;
    int bypass;

    if (!list || WORD(list, 0x00u) != FW_A_00028E24 || HALF(list, 0x1Cu) != 0x3302u)
        return 0u;
    model = (u8 *)WORD(list, 0x8Cu);
    if (!model || WORD(model, 0x00u) != FW_A_00023334)
        return 0u;
    ui = (u8 *)WORD(model, 0x18u);
    if (!ui || WORD(ui, 0x00u) != FW_A_00026318)
        return 0u;
    query = (u8 *)WORD(ui, 0x1Cu);
    if (!query)
        return 0u;

    bypass = (artist_chrono_mode(query) != 0u && HALF(query, 0x670u) == 0u) ? 1 : 0;
    if (!bypass) {
        u8 *index = (u8 *)WORD(query, 0xA9Cu);
        u32 n = WORD(query, 0xAA0u);
        if (index && n >= 2u && n <= 65535u && index[n * 4u] == 0u)
            bypass = 1;
    }
    if (!bypass)
        return 0u;

    u8 *state = (u8 *)WORD(list, 0xE4u);
    if (state && WORD(state, 44u) == 0x4C545234u)
        letters_close(list, state, 1u);
    return 1u;
}
#endif
