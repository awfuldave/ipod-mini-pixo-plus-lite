/* Now Playing shortcuts for Mini 2G 1.4.1. Called on the UI thread by Pixo selectors.
 * -2 checks availability; -3 starts a fresh browse after script history unwind.
 * All stock row arguments retain the original native selector.
 * No retained metadata pointers, timers, or writable globals.
 * Note: marquee dwell hook (0x0CB938) is owned by menu_scroll_pause.S, and
 * Repeat uses the native Settings toggle row directly (no dead repeat_album).
 */
#include "../common/fw_addrs.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
#define WORD(p, o) (*(u32 *)((u8 *)(p) + (o)))
#define HALF(p, o) (*(u16 *)((u8 *)(p) + (o)))
#define CALL(a, t) ((t)(a))

#ifdef FEATURE_BROWSE_BACKSTACK
#include "../browse_backstack/browse_backstack.h"
#endif

static int browse(u8 *ui, int operation, int album) {
    u8 *query = (u8 *)WORD(ui, 0x1c);
    u16 *name = (u16 *)(ui + (album ? 0x628 : 0x428));
    if (!query || !WORD(query, 0x44) || !WORD(query, 0xa7c) ||
        !WORD(query, 0xa80) || !HALF(ui, 0x28) ||
        !name[0] || name[0] > 255)
        return 0;
    if (operation == -2)
        return 1;
    /* Only a metadata copy is needed. 0x0BFC14 invalidates all six native browse
     * indexes and per-track predicates, leaving the playing queue untouched.
     */
    u16 copy[256];
    u32 length = name[0];
    for (u32 i = 0; i <= length; ++i)
        copy[i] = name[i];
#ifdef FEATURE_BROWSE_BACKSTACK
    if (browse_backstack_is_active()) {
        if (!bb_unwind_to_detour_base(ui)) {
            bb_reset_all();
            bb_capture_before_browse(ui);
        }
    } else {
        bb_capture_before_browse(ui);
    }
#endif
    if (CALL(FW_A_000BFC14, int (*)(u8 *, int))(query, 0)) {
#ifdef FEATURE_BROWSE_BACKSTACK
        bb_discard_snap();
#endif
        return 0;
    }
    /* Match the ordinary Albums screen, including clearing podcast ordering.
     * The Songs activation does not set this itself; it inherits its parent.
     */
    CALL(FW_A_000DB440, void (*)(u8 *, int))(ui, 3);
    u16 *filter = (u16 *)(query + (album ? 0x670 : 0x270));
    for (u32 i = 0; i <= length; ++i)
        filter[i] = copy[i];
    for (u32 offset = 0x1500; offset <= 0x1510; offset += 4)
        WORD(ui, offset) = (u32)-1;
    for (u32 offset = 0x1824; offset <= 0x1838; offset += 4)
        WORD(ui, offset) = (u32)-1;
    ui[0x18a4] = 0;
    ui[0x18a5] = album ? 9 : 5;
#ifdef FEATURE_BROWSE_BACKSTACK
    bb_reset_dest_list(album ? 0x260Eu : 0x260Fu);
#endif
    return 1;
}

#ifdef FEATURE_COMPILATIONS
extern int compilations_script(u8 *ui, int op);
#endif

int actions_artist(u8 *ui, int row) {
#ifdef FEATURE_COMPILATIONS
    if (row == -4 || row == -5 || (row <= -16 && row >= -49))
        return compilations_script(ui, row);
#endif
    if (row == -2 || row == -3)
        return browse(ui, row, 0);
    return CALL(FW_A_000BEAFC, int (*)(u8 *, int))(ui, row);
}

int actions_album(u8 *ui, int row) {
    if (row == -2 || row == -3)
        return browse(ui, row, 1);
    return CALL(FW_A_000BE920, int (*)(u8 *, int))(ui, row);
}
