/* Display & Menu Scroll Options for iPod Mini 2G (Pixo OS 1.4.1).
 *
 * Persists in prefs[0xB22] (0x00 default, unused 2B struct pad in 0x0B3C payload):
 *   bit 0:    Now Playing Layout (0 = 3 Lines [Title/Artist/Album], 1 = 2 Lines [Stock])
 *   bits 1..3: Text Speed (0 = Normal, 1 = Slow, 2 = Fast, 3 = Faster, 4 = Off)
 *              Applies to menu rows (dwell 1250) and Now Playing lines (dwell 5000).
 *
 * Live view state & COP/CPU visibility: g_display_opts lives in uncached 0x1452xxxx .bss
 * (4 B .bss, 0 B .data).
 */
#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed int s32;

#define DO_PROP_NP          0x61BEu
#define DO_STR_3LINE        0x618Cu
#define DO_STR_2LINE        0x618Du

#define DO_PROP_SCROLL      0x61BFu
#define DO_STR_NORMAL       0x61C1u
#define DO_STR_SLOW         0x61C2u
#define DO_STR_FAST         0x618Eu
#define DO_STR_FASTER       0x618Fu
#define STOCK_STR_OFF       0x27A2u

#define STOCK_CMD_TOGGLE    0x283Fu
#define TAG_PRID            0x70724944u
#define TAG_WILDCARD        0x2A2A2A2Au

#define PREFS_DO_OFF        0x0B22u
#define ADDR_APP_MGR_VT     FW_A_10419D30

#define WORD(base, off) (*(volatile u32 *)((u32)(base) + (off)))
#define CALL(addr, type) ((type)(addr))

volatile u32 g_display_opts;

static u32 sanitize_display_opts(u32 raw) {
    u32 two = raw & 1u;
    u32 mode = (raw >> 1) & 7u;
    if (mode > 4u) mode = 0u;
    return two | (mode << 1) | (raw & 0xF0u);
}

static void notify_settings_prop(u8 *settings, u32 prop) {
    u32 vt = WORD(settings, 0u);
    if (!vt) return;
    CALL(vt + WORD(vt, 0x48u), void (*)(u8 *, u32, u32))(settings, TAG_WILDCARD, prop);
}

#ifdef DISPLAY_OPTS_WITH_MENU_SCROLL
static const u16 k_scroll_str_ids[5] = {
    DO_STR_NORMAL,
    DO_STR_SLOW,
    DO_STR_FAST,
    DO_STR_FASTER,
    STOCK_STR_OFF,
};

/* {tick_ms, step_px, init_dwell_ms, mid_dwell_ms} for modes 0..3.
 * Now Playing lines use the same tick/step with a 4x initial dwell and a 2.5x
 * mid dwell: Normal 5000/2100, Slow 5000/1500, Fast 3000/1000, Faster 1800/525 ms.
 * Slow (140 ms / 4 px / 5000 ms / 1500 ms) is exactly the stock Now Playing profile.
 */
#define SCROLL_DWELL_NOW_PLAYING 5000u
static const u16 k_scroll_cfg[4][4] = {
    { 140u, 8u, 1250u, 840u },
    { 140u, 4u, 1250u, 600u },
    { 100u, 8u,  750u, 400u },
    {  70u, 8u,  450u, 210u },
};

void display_opts_sched_menu(u8 *view, u32 is_pause) {
    u32 mode = (g_display_opts >> 1) & 7u;
    u32 ms;
    if (mode > 4u) mode = 0u;
    if (mode == 4u) {
        WORD(view, 0xECu) = 0u;
        view[0x124u] = 0u;
        CALL(FW_A_000CC7F4, void (*)(u8 *))(view + 0xFCu);
        return;
    }
    WORD(view, 0xE8u) = (u32)k_scroll_cfg[mode][1];
    if (is_pause == 1u) {
        u32 now_playing = (WORD(view, 0xE4u) == SCROLL_DWELL_NOW_PLAYING);
        if (WORD(view, 0xECu) == 0u) {
            ms = (u32)k_scroll_cfg[mode][2];
            if (now_playing) ms <<= 2;
        } else {
            ms = (u32)k_scroll_cfg[mode][3];
            if (now_playing) ms = (ms * 5u) >> 1;
        }
        view[0x124u] = 1u;
    } else {
        ms = (u32)k_scroll_cfg[mode][0];
        view[0x124u] = 0u;
    }
    CALL(FW_A_000C6DB4, void (*)(u8 *, u32))(view + 0xFCu, ms);
    CALL(FW_A_000CBA30, void (*)(u8 *))(view + 0xFCu);
}
#endif

#ifdef DISPLAY_OPTS_WITH_ALBUM_VIEW
static u8 *do_get_view_mgr(void) {
    if (*(volatile u32 *)ADDR_APP_MGR_VT == 0u) return (u8 *)0;
    return CALL(FW_A_0006966C, u8 *(*)(void))();
}

static u8 *do_find_view(u8 *root, s32 id) {
    if (!root) return (u8 *)0;
    return CALL(FW_A_00061848, u8 *(*)(u8 *, u32, s32))(root, TAG_WILDCARD, id);
}

static void do_relayout(u8 *view) {
    if (view) CALL(FW_A_000C4650, void (*)(u8 *))(view);
}

static void do_set_word(u8 *view, u32 off, u32 val) {
    if (view) {
        WORD(view, off) = val;
        do_relayout(view);
    }
}

void np_layout_apply(u8 *view_mgr, u32 two_line) {
    u8 *root, *v3308, *v3322, *parent;
    if (!view_mgr) return;
    root = (u8 *)WORD(view_mgr, 0x18u);
    if (!root) return;
    v3308 = do_find_view(root, 0x3308);
    if (!v3308) return;

    v3322 = do_find_view(v3308, 0x3322);
    if (v3322) {
        u32 vt = WORD(v3322, 0u);
        if (vt) {
            CALL(vt + WORD(vt, 0x90u), void (*)(u8 *, u32))(
                v3322, (two_line != 0u) ? 0u : 1u
            );
        }
        if (two_line == 0u) {
            v3322[0xD4u] = 1u;
            do_relayout(v3322);
        }
    }

    /* BMap 0x2624 remains parent-anchored at (0x80000002, +4) in both modes. */
    do_set_word(do_find_view(v3308, (s32)0xFFFFFF3Eu), 0x30u, two_line ? 0x29u : 0x20u);
    do_set_word(do_find_view(v3308, (s32)0xFFFFFF3Du), 0x30u, two_line ? 0x14u : 0x0Eu);

    parent = do_find_view(v3308, 0x2634);
    if (parent) {
        do_set_word(do_find_view(parent, 0x3325), 0x30u, two_line ? 0x0Fu : 0x05u);
        do_relayout(parent);
    }

    parent = do_find_view(v3308, 0x2637);
    if (parent) {
        do_set_word(do_find_view(parent, 0x25B4), 0x30u, two_line ? 0x0Du : 0x03u);
        do_set_word(do_find_view(parent, 0x25B5), 0x30u, two_line ? 0x0Du : 0x03u);
        do_relayout(parent);
    }

    parent = do_find_view(v3308, 0x2639);
    if (parent) {
        do_set_word(do_find_view(parent, 0x3325), 0x30u, two_line ? 0x0Fu : 0x05u);
        do_relayout(parent);
    }

    parent = do_find_view(v3308, 0x263A);
    if (parent) {
        do_set_word(do_find_view(parent, 0x3327), 0x30u, two_line ? 0x08u : 0x03u);
        do_relayout(parent);
    }

    parent = do_find_view(v3308, 0x3312);
    if (parent) {
        do_set_word(do_find_view(parent, 0x3320), 0x48u, two_line ? 0x0Fu : 0x0Du);
        do_set_word(do_find_view(parent, 0x3321), 0x48u, two_line ? 0x0Fu : 0x0Du);
        do_relayout(parent);
    }

    parent = do_find_view(v3308, 0x3313);
    if (parent) {
        do_set_word(do_find_view(parent, 0x5001), 0x48u, two_line ? 0x0Fu : 0x0Du);
        do_set_word(do_find_view(parent, 0x5006), 0x48u, two_line ? 0x0Fu : 0x0Du);
        do_relayout(parent);
    }

    do_relayout(v3308);
}

void display_opts_on_view_ready(u8 *view_mgr) {
    if ((g_display_opts & 1u) != 0u)
        np_layout_apply(view_mgr, 1u);
}
#endif

void display_opts_sync_prefs(u8 *prefs) {
    u32 old = g_display_opts;
    u32 clean = sanitize_display_opts(prefs ? (u32)prefs[PREFS_DO_OFF] : 0u);
    if (prefs) prefs[PREFS_DO_OFF] = (u8)clean;
    g_display_opts = clean;
#ifdef DISPLAY_OPTS_WITH_ALBUM_VIEW
    if ((((old ^ clean) & 1u) != 0u) || ((clean & 1u) != 0u)) {
        u8 *vm = do_get_view_mgr();
        if (vm) np_layout_apply(vm, clean & 1u);
    }
#endif
    (void)old;
}

void display_opts_reset_prefs(void) {
    u32 old = g_display_opts;
    g_display_opts = 0u;
#ifdef DISPLAY_OPTS_WITH_ALBUM_VIEW
    if ((old & 1u) != 0u) {
        u8 *vm = do_get_view_mgr();
        if (vm) np_layout_apply(vm, 0u);
    }
#endif
    (void)old;
}

u32 display_opts_get(u8 *settings, u32 prop_id) {
    u8 *bridge = settings ? (u8 *)WORD(settings, 0x58u) : (u8 *)0;
    u8 *prefs = bridge ? (u8 *)WORD(bridge, 0x00u) : (u8 *)0;
    u32 raw = sanitize_display_opts(prefs ? (u32)prefs[PREFS_DO_OFF] : g_display_opts);
#ifdef DISPLAY_OPTS_WITH_ALBUM_VIEW
    if (prop_id == DO_PROP_NP)
        return ((raw & 1u) != 0u) ? DO_STR_2LINE : DO_STR_3LINE;
#endif
#ifdef DISPLAY_OPTS_WITH_MENU_SCROLL
    if (prop_id == DO_PROP_SCROLL)
        return (u32)k_scroll_str_ids[(raw >> 1) & 7u];
#endif
    (void)raw;
    (void)prop_id;
    return 0u;
}

int display_opts_set(u8 *settings, u32 tag, u32 prop_id, const u16 *val_ptr) {
    u8 *bridge, *prefs;
    u32 val, old_raw, clean, new_raw;
    if (!settings || tag != TAG_PRID || !val_ptr) return 0;
    bridge = (u8 *)WORD(settings, 0x58u);
    prefs = bridge ? (u8 *)WORD(bridge, 0x00u) : (u8 *)0;
    if (!prefs) return 0;
    old_raw = (u32)prefs[PREFS_DO_OFF];
    clean = sanitize_display_opts(old_raw);
    val = (u32)(*val_ptr);
    new_raw = clean;

#ifdef DISPLAY_OPTS_WITH_ALBUM_VIEW
    if (prop_id == DO_PROP_NP) {
        u32 two;
        if (val == STOCK_CMD_TOGGLE)
            two = (clean & 1u) ^ 1u;
        else if (val == DO_STR_3LINE)
            two = 0u;
        else if (val == DO_STR_2LINE)
            two = 1u;
        else
            return 0;
        new_raw = (clean & ~0x01u) | (two & 1u);
        if (new_raw != old_raw) {
            prefs[PREFS_DO_OFF] = (u8)new_raw;
            g_display_opts = new_raw;
            if (((clean ^ new_raw) & 1u) != 0u) {
                u8 *vm = do_get_view_mgr();
                if (vm) np_layout_apply(vm, two);
            }
            CALL(FW_A_000992B0, void (*)(u8 *))(prefs);
            notify_settings_prop(settings, DO_PROP_NP);
        }
        return 1;
    }
#endif
#ifdef DISPLAY_OPTS_WITH_MENU_SCROLL
    if (prop_id == DO_PROP_SCROLL) {
        u32 mode = (clean >> 1) & 7u;
        if (val == STOCK_CMD_TOGGLE) {
            mode = (mode >= 4u) ? 0u : (mode + 1u);
        } else {
            u32 i, found = 0u;
            for (i = 0u; i < 5u; ++i) {
                if (val == (u32)k_scroll_str_ids[i]) {
                    mode = i;
                    found = 1u;
                    break;
                }
            }
            if (!found) return 0;
        }
        new_raw = (clean & ~0x0Eu) | (mode << 1);
        if (new_raw != old_raw) {
            prefs[PREFS_DO_OFF] = (u8)new_raw;
            g_display_opts = new_raw;
            CALL(FW_A_000992B0, void (*)(u8 *))(prefs);
            notify_settings_prop(settings, DO_PROP_SCROLL);
        }
        return 1;
    }
#endif
    (void)new_raw;
    (void)val;
    (void)prop_id;
    return 0;
}
