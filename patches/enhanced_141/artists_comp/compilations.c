/* Compilations for iPod Mini 2G (Pixo OS 1.4.1): Settings toggle, Music -> Compilations.
 *
 * One setting (Settings -> Compilations, prop/Str 0x61C3) drives everything:
 *   On  (default): compilation-only artists are hidden from Music -> Artists and the
 *                  Music menu gains a Compilations row listing compilation albums.
 *   Off:           stock behaviour (no row, Artists unfiltered).
 *
 * Persists in prefs[0xB39] bit 0 (1 = Off, so a zeroed byte means On).
 *
 * Settings -> Main Menu -> Compilations (prop 0x61C7) puts the same list on the Main Menu.
 * It is one more bit (0x00800000, unused by stock) in the stock Main Menu mask at
 * prefs[0xB34], so stock "Reset Main Menu" / "Reset All Settings" turn it back Off. The
 * Main Menu row reads On only while the Compilations setting itself is On.
 *
 * Music -> Compilations reuses the stock Artist -> Albums path with a sentinel artist
 * filter (length 1, char 0xFFFF) in Query+0x270. Query::item_matches (0x04C5EC) is the
 * single choke point for every album/song index and queue copy, so
 * compilations_artist_match_hook turns that sentinel into "track[0x11] & 2". Stock
 * filter invalidation, the per-item match cache and browse_backstack's filter
 * snapshot/restore then all work unchanged.
 * Zero .data, zero .bss.
 */
#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define WORD(p, o) (*(volatile u32 *)((u8 *)(p) + (o)))
#define HALF(p, o) (*(volatile u16 *)((u8 *)(p) + (o)))
#define CALL(a, t) ((t)(a))

#define PREFS_COMP_OFF      0x0B39u
#define COMP_PROP           0x61C3u
#define COMP_MAIN_PROP      0x61C7u
/* Plain On/Off options sharing prefs[0xB39]: prop 0x61C9 + n <-> bit (n + 1), 1 = Off, so a
 * zeroed byte (fresh prefs, Reset All Settings) means everything On.
 *   0x61C9 Hold Menu  (On: Hold-MENU jumps to the Main Menu; Off: stock backlight toggle)
 *   0x61CA On-The-Go  (On: stock; Off: On-The-Go rows and the playlist are hidden)
 */
#define OPT_PROP_FIRST      0x61C9u
#define OPT_PROP_LAST       0x61CAu
/* Settings -> Main Menu -> Playing Queue: Main Menu mask bit 0x00100000 (unused by stock). */
#define PQ_MAIN_PROP        0x61CBu
#define PQ_MAIN_BIT         0x00100000u
/* Settings -> Music Menu: prop 0x61D0 + n <-> bit n of the 16-bit word at prefs[0xB3A]
 * (1 = hidden, so zeroed prefs show everything). n: 0 Playlists, 1 Artists, 2 Albums,
 * 3 Compilations, 4 Songs, 5 Podcasts, 6 Genres, 7 Composers, 8 Audiobooks, 9 Playing Queue,
 * 10 Search.
 */
#define MUSIC_PROP_FIRST    0x61D0u
#define MUSIC_PROP_LAST     0x61DAu
#define MUSIC_ITEM_COMP     3u
#define MUSIC_ITEM_QUEUE    9u
#define PREFS_MUSIC_HIDE    0x0B3Au
#define PREFS_MAIN_MASK     0x0B34u
#define COMP_MAIN_BIT       0x00800000u
#define COMP_SENTINEL       0xFFFFu
#define STOCK_STR_ON        0x27A1u
#define STOCK_STR_OFF       0x27A2u
#define STOCK_CMD_TOGGLE    0x283Fu
#define TAG_PRID            0x70724944u
#define TAG_WILDCARD        0x2A2A2A2Au

#define FW_QUERY_RESET          CALL(FW_A_000BFC14, int (*)(u8 *, int))
#define FW_UI_SET_SORT          CALL(FW_A_000DB440, void (*)(u8 *, int))
#define FW_QUERY_INV_ARTISTS    CALL(FW_A_0008C3B8, void (*)(u8 *))
#define FW_PREFS_MARK_DIRTY     CALL(FW_A_000992B0, void (*)(u8 *))
#define FW_GET_OWNER            CALL(FW_A_0006D27C, u8 *(*)(void))
#define FW_MAIN_MASK_SET        CALL(FW_A_000C4358, void (*)(u8 *, u32))

static u8 *settings_prefs(u8 *settings) {
    u8 *bridge = settings ? (u8 *)WORD(settings, 0x58u) : (u8 *)0;
    return bridge ? (u8 *)WORD(bridge, 0x00u) : (u8 *)0;
}

static int comp_enabled(u8 *ui) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *prefs = query ? (u8 *)WORD(query, 0x00u) : (u8 *)0;
    return (prefs && (prefs[PREFS_COMP_OFF] & 1u) == 0u) ? 1 : 0;
}

/* Mirrors np_actions' Browse Artist: fresh query, Albums ordering, artist filter set,
 * list selections reset. The filter is the sentinel instead of a real artist name.
 */
static int comp_enter(u8 *ui) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    if (!query || !WORD(query, 0xA7Cu) || !WORD(query, 0xA80u))
        return 0;
    if (FW_QUERY_RESET(query, 0))
        return 0;
    FW_UI_SET_SORT(ui, 3);
    HALF(query, 0x270u) = 1u;
    HALF(query, 0x272u) = COMP_SENTINEL;
    HALF(query, 0x274u) = 0u;
    for (u32 offset = 0x1500u; offset <= 0x1510u; offset += 4u)
        WORD(ui, offset) = (u32)-1;
    for (u32 offset = 0x1824u; offset <= 0x1838u; offset += 4u)
        WORD(ui, offset) = (u32)-1;
    ui[0x18A4u] = 0u;
    ui[0x18A5u] = 5u;
    return 1;
}

/* Script entry via Query selector 0xE6 (np_actions' actions_artist):
 *   -4: is the Compilations setting On?   -5: enter the Compilations album list.
 */
static u32 music_hidden(const u8 *prefs) {
    return (u32)prefs[PREFS_MUSIC_HIDE] | ((u32)prefs[PREFS_MUSIC_HIDE + 1u] << 8);
}

/* Is a menu row shown?  item 0..10: Music menu rows (see MUSIC_PROP_FIRST);
 * item 16: Main Menu Compilations, item 17: Main Menu Playing Queue.
 */
/* Is there a live playing queue (the same test up_next uses before opening its screen)? */
static int queue_loaded(u8 *ui) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *app = query ? (u8 *)WORD(query, 0x00u) : (u8 *)0;
    u8 *audio = app ? (u8 *)WORD(app, 0x04u) : (u8 *)0;
    u8 *queue = query ? (u8 *)WORD(query, 0x44u) : (u8 *)0;
    u8 *root, *cur;
    if (!audio || !queue || WORD(audio, 0x2A4u) != (u32)queue)
        return 0;
    root = (u8 *)WORD(queue, 0x24u);
    cur = (u8 *)WORD(audio, 0x2A8u);
    return (root && cur && WORD(cur, 0x00u) == (u32)queue && HALF(root, 0x2Eu) != 0u) ? 1 : 0;
}

/* The playing song's queue item when it can be added to On-The-Go: something is loaded,
 * On-The-Go exists and is not the list being played. (Ported from upstream otg_actions.)
 */
static u8 *otg_addable_item(u8 *ui, u8 **otg_out) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *app = query ? (u8 *)WORD(query, 0x00u) : (u8 *)0;
    u8 *audio = app ? (u8 *)WORD(app, 0x04u) : (u8 *)0;
    u8 *queue = query ? (u8 *)WORD(query, 0x44u) : (u8 *)0;
    u8 *otg = query ? (u8 *)WORD(query, 0x48u) : (u8 *)0;
    u8 *item;
    if (!audio || !queue || !otg || queue == otg ||
        WORD(queue, 4u) != 0x706c7374u || WORD(otg, 4u) != 0x706c7374u ||
        WORD(queue, 0xCu) != WORD(otg, 0xCu) || !WORD(otg, 0x24u) ||
        WORD(audio, 0x2A4u) != (u32)queue)
        return (u8 *)0;
    item = (u8 *)WORD(audio, 0x2A8u);
    if (!item || WORD(item, 0u) != (u32)queue || !WORD(item, 0x10u) || !WORD(item, 0x20u) ||
        (item[0x1Du] & 1u))
        return (u8 *)0;
    *otg_out = otg;
    return item;
}

/* Now Playing sheet -> Add to On-The-Go: append the playing song with the same lock and
 * append primitive as the stock list gesture (0x0463F8). Returns 1 when it was added.
 */
static int otg_add_playing(u8 *ui) {
    u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
    u8 *app = query ? (u8 *)WORD(query, 0x00u) : (u8 *)0;
    u8 *lock = query ? (u8 *)WORD(query, 0xA70u) : (u8 *)0;
    u8 *otg = (u8 *)0, *item;
    int added = 0;
    if (!app || !lock || (app[PREFS_COMP_OFF] & 4u))
        return 0;
    CALL(0x00093A78, void (*)(u8 *))(lock);
    item = otg_addable_item(ui, &otg);          /* re-read under the lock */
    if (item && WORD(query, 0xA70u) == (u32)lock &&
        HALF((u8 *)WORD(otg, 0x24u), 0x2Eu) < 1000u &&
        CALL(0x00046FAC, u8 *(*)(u8 *, u8 *, int, int))(item, otg, 0, 0)) {
        app[0xB46u] = 1;
        added = 1;
    }
    CALL(0x000D8170, void (*)(u8 *))(lock);
    if (added)
        CALL(0x000D9478, void (*)(u8 *))(ui);
    return added;
}

/* ui is given when a menu is being drawn (the Playing Queue rows then also need a queue);
 * the Settings lists pass 0 and show the stored choice.
 */
static int menu_item_visible(const u8 *prefs, u32 item, u8 *ui) {
    u32 comp_on = (prefs[PREFS_COMP_OFF] & 1u) == 0u;
    if (ui && (item == MUSIC_ITEM_QUEUE || item == 17u) && !queue_loaded(ui))
        return 0;
    if (item <= MUSIC_PROP_LAST - MUSIC_PROP_FIRST) {
        if (item == MUSIC_ITEM_COMP && !comp_on)
            return 0;
        return ((music_hidden(prefs) >> item) & 1u) ? 0 : 1;
    }
    if (item == 16u)
        return (comp_on && (WORD(prefs, PREFS_MAIN_MASK) & COMP_MAIN_BIT)) ? 1 : 0;
    if (item == 17u)
        return (WORD(prefs, PREFS_MAIN_MASK) & PQ_MAIN_BIT) ? 1 : 0;
    return 0;
}

int compilations_script(u8 *ui, int op) {
    if (op <= -16) {
        /* -16 Hold Menu On?  -17 On-The-Go On?  -18 add playing song to On-The-Go
         * -19 can the playing song be added?  -32 - item: is that menu row shown? */
        u8 *query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
        u8 *prefs = query ? (u8 *)WORD(query, 0x00u) : (u8 *)0;
        if (!prefs)
            return 1;
        if (op == -18)          /* Now Playing sheet: add the playing song */
            return otg_add_playing(ui);
        if (op == -19) {        /* Now Playing sheet: show the Add to On-The-Go row? */
            u8 *otg;
            return (!(prefs[PREFS_COMP_OFF] & 4u) && otg_addable_item(ui, &otg)) ? 1 : 0;
        }
        if (op >= -17)
            return ((prefs[PREFS_COMP_OFF] >> (u32)(-15 - op)) & 1u) ? 0 : 1;
        if (op <= -32 && op >= -32 - 17)
            return menu_item_visible(prefs, (u32)(-32 - op), ui);
        return 0;
    }
    if (op == -4)
        return comp_enabled(ui);
    if (op == -5)
        return comp_enabled(ui) ? comp_enter(ui) : 0;
    return 0;
}

/* Settings::get_property for our props: 1 = On, 0 = Off, -1 = not ours. */
int compilations_get(u8 *settings, u32 prop) {
    const u8 *prefs;
    if (prop < COMP_PROP || prop > MUSIC_PROP_LAST)
        return -1;
    if (prop != COMP_PROP && prop != COMP_MAIN_PROP && prop != PQ_MAIN_PROP &&
        !(prop >= OPT_PROP_FIRST && prop <= OPT_PROP_LAST) && prop < MUSIC_PROP_FIRST)
        return -1;
    prefs = settings_prefs(settings);
    if (!prefs)
        return (prop == COMP_MAIN_PROP || prop == PQ_MAIN_PROP) ? 0 : 1;
    if (prop == COMP_PROP)
        return (prefs[PREFS_COMP_OFF] & 1u) ? 0 : 1;
    if (prop == COMP_MAIN_PROP)
        return menu_item_visible(prefs, 16u, (u8 *)0);
    if (prop == PQ_MAIN_PROP)
        return menu_item_visible(prefs, 17u, (u8 *)0);
    if (prop <= OPT_PROP_LAST)
        return ((prefs[PREFS_COMP_OFF] >> (prop - OPT_PROP_FIRST + 1u)) & 1u) ? 0 : 1;
    return ((music_hidden(prefs) >> (prop - MUSIC_PROP_FIRST)) & 1u) ? 0 : 1;
}

static void comp_notify(u8 *settings, u32 prop) {
    u32 vt = WORD(settings, 0u);
    if (vt)
        CALL(vt + WORD(vt, 0x48u), void (*)(u8 *, u32, u32))(settings, TAG_WILDCARD, prop);
}

/* Settings -> Main Menu -> Compilations: one bit of the stock Main Menu mask. */
static u32 comp_main_set(u8 *settings, u8 *prefs, const u16 *value, u32 prop, u32 bit) {
    u32 mask = WORD(prefs, PREFS_MAIN_MASK);
    u32 on = (mask & bit) ? 1u : 0u, next;
    switch (*value) {
    case STOCK_STR_ON:     next = 1u; break;
    case STOCK_STR_OFF:    next = 0u; break;
    case STOCK_CMD_TOGGLE: next = on ^ 1u; break;
    default: return 0u;
    }
    if (next != on) {
        /* Stock Main Menu mask setter: stores the mask and marks prefs dirty. */
        FW_MAIN_MASK_SET((u8 *)WORD(settings, 0x58u), next ? (mask | bit) : (mask & ~bit));
        comp_notify(settings, prop);
    }
    return 1u;
}

u32 compilations_set(u8 *settings, u32 tag, const u16 *value, u32 prop) {
    u8 *prefs;
    u32 off, next;
    if (!settings || tag != TAG_PRID || !value)
        return 0u;
    prefs = settings_prefs(settings);
    if (!prefs)
        return 0u;
    if (prop == COMP_MAIN_PROP)
        return comp_main_set(settings, prefs, value, prop, COMP_MAIN_BIT);
    if (prop == PQ_MAIN_PROP)
        return comp_main_set(settings, prefs, value, prop, PQ_MAIN_BIT);
    if (prop >= MUSIC_PROP_FIRST && prop <= MUSIC_PROP_LAST) {
        u32 bit = 1u << (prop - MUSIC_PROP_FIRST), hide = music_hidden(prefs);
        off = (hide & bit) ? 1u : 0u;
        switch (*value) {
        case STOCK_STR_ON:     next = 0u; break;
        case STOCK_STR_OFF:    next = 1u; break;
        case STOCK_CMD_TOGGLE: next = off ^ 1u; break;
        default: return 0u;
        }
        if (next != off) {
            hide ^= bit;
            prefs[PREFS_MUSIC_HIDE] = (u8)hide;
            prefs[PREFS_MUSIC_HIDE + 1u] = (u8)(hide >> 8);
            FW_PREFS_MARK_DIRTY(prefs);
            comp_notify(settings, prop);
        }
        return 1u;
    }
    if (prop != COMP_PROP && !(prop >= OPT_PROP_FIRST && prop <= OPT_PROP_LAST))
        return 0u;
    if (prop >= OPT_PROP_FIRST && prop <= OPT_PROP_LAST) {
        u32 bit = 2u << (prop - OPT_PROP_FIRST);
        off = ((u32)prefs[PREFS_COMP_OFF] & bit) ? 1u : 0u;
        switch (*value) {
        case STOCK_STR_ON:     next = 0u; break;
        case STOCK_STR_OFF:    next = 1u; break;
        case STOCK_CMD_TOGGLE: next = off ^ 1u; break;
        default: return 0u;
        }
        if (next != off) {
            prefs[PREFS_COMP_OFF] = (u8)(prefs[PREFS_COMP_OFF] ^ bit);
            FW_PREFS_MARK_DIRTY(prefs);
            comp_notify(settings, prop);
            if (prop == OPT_PROP_LAST) {
                /* On-The-Go: stock only recounts the Playlists rows on database
                 * events, so recount now (0x0C8358 goes through our count hook). */
                u8 *owner = FW_GET_OWNER();
                u8 *ui = owner ? (u8 *)WORD(owner, 0x18u) : (u8 *)0;
                if (ui)
                    CALL(0x000C8358, void (*)(u8 *))(ui);
            }
        }
        return 1u;
    }
    off = (u32)prefs[PREFS_COMP_OFF] & 1u;
    switch (*value) {
    case STOCK_STR_ON:     next = 0u; break;
    case STOCK_STR_OFF:    next = 1u; break;
    case STOCK_CMD_TOGGLE: next = off ^ 1u; break;
    default: return 0u;
    }
    if (next != off) {
        u8 *owner, *ui, *query;
        prefs[PREFS_COMP_OFF] = (u8)((prefs[PREFS_COMP_OFF] & ~1u) | next);
        FW_PREFS_MARK_DIRTY(prefs);
        comp_notify(settings, COMP_PROP);
        comp_notify(settings, COMP_MAIN_PROP);
        /* The cached Artists index was built under the old setting. */
        owner = FW_GET_OWNER();
        ui = owner ? (u8 *)WORD(owner, 0x18u) : (u8 *)0;
        query = ui ? (u8 *)WORD(ui, 0x1Cu) : (u8 *)0;
        if (query)
            FW_QUERY_INV_ARTISTS(query);
    }
    return 1u;
}
