#!/usr/bin/env python3
"""ARMv4T emulator checks for the Compilations feature against a built firmware.

Usage: python tests/test_compilations_emu.py [build/mini2g_141_enhanced_osos.bin build/enhanced_141.elf]
Reuses the pure-Python CPU emulator from scripts/verify_build_141.py.
"""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from elftools.elf.elffile import ELFFile  # noqa: E402
from verify_build_141 import ARMv4TEmu  # noqa: E402

args = sys.argv[1:]
osos_path = Path(args[0]) if args else ROOT / "build" / "mini2g_141_enhanced_osos.bin"
elf_path = Path(args[1]) if len(args) > 1 else ROOT / "build" / "enhanced_141.elf"
OSOS = osos_path.read_bytes()
with elf_path.open("rb") as fh:
    SYM = {s.name: s["st_value"] for s in ELFFile(fh).get_section_by_name(".symtab").iter_symbols() if s.name}

SENTINEL = 0xFFFF
PREFS_COMP = 0xB39
fails = []


def check(name, cond, detail=""):
    print(("PASS" if cond else "FAIL") + f": {name}" + (f" ({detail})" if detail else ""))
    if not cond:
        fails.append(name)


def new_env(comp_off=0):
    e = ARMv4TEmu(OSOS)
    e.reset_regs()
    prefs = e.alloc(0xC00)
    e.write8(prefs + PREFS_COMP, comp_off)
    query = e.alloc(0xB00)
    e.write32(query, prefs)
    e.write32(query + 0xA7C, e.alloc(16))
    e.write32(query + 0xA80, 1)
    ui = e.alloc(0x1900)
    e.write32(ui + 0x1C, query)
    return e, prefs, query, ui


def mk_item(e, comp):
    trk = e.alloc(0x100)
    e.write8(trk + 0x11, 2 if comp else 0)
    item = e.alloc(0x30)
    e.write32(item, e.alloc(0x140))
    e.write32(item + 0x20, trk)
    return item


def set_artist_filter(e, query, chars):
    e.write16(query + 0x270, len(chars))
    for i, c in enumerate(chars):
        e.write16(query + 0x272 + 2 * i, c)


# --- 1. Query::item_matches (0x04C5EC) with the sentinel artist filter -------------
def run_match(chars, comp, track_artist):
    e, _, query, _ = new_env()
    set_artist_filter(e, query, chars)
    item = mk_item(e, comp)
    name = e.alloc(64)
    for i, c in enumerate(track_artist):
        e.write16(name + 2 * i, c)
    calls = []

    def get_artist(em):
        em.write32(em.regs[1], name)
        em.write32(em.regs[2], len(track_artist))
        em.regs[0] = 0

    def icmp(em):
        a = [em.read16(em.regs[1] + 2 * i) for i in range(em.regs[2])]
        n = em.read32(em.regs[13])
        b = [em.read16(em.regs[3] + 2 * i) for i in range(n)]
        calls.append((a, b))
        em.regs[0] = 0 if a == b else 1

    e.stubs[0x074B28] = get_artist
    e.stubs[0x040CDC] = icmp
    e.regs[0], e.regs[1] = query, item
    e.run(0x04C5EC)
    return e.regs[0], calls, e.read8(item + 0x1C)


r, calls, cache = run_match([SENTINEL], True, [ord("A")])
check("sentinel filter matches a compilation track", r == 1 and not calls and cache == 1, f"r={r} cache={cache}")
r, calls, cache = run_match([SENTINEL], False, [ord("A")])
check("sentinel filter rejects a non-compilation track", r == 0 and not calls and cache == 2, f"r={r} cache={cache}")
r, calls, _ = run_match([ord("A")], False, [ord("A")])
check("real 1-char artist filter still uses the stock compare (match)", r == 1 and len(calls) == 1)
r, calls, _ = run_match([ord("A")], True, [ord("B")])
check("real 1-char artist filter still uses the stock compare (mismatch)", r == 0 and len(calls) == 1)
r, calls, _ = run_match([SENTINEL, SENTINEL], True, [SENTINEL, SENTINEL])
check("2-char filter starting with 0xFFFF is not the sentinel", r == 1 and len(calls) == 1)
r, calls, _ = run_match([], False, [ord("A")])
check("no artist filter matches everything", r == 1 and not calls)


# --- 2. artists_filter_hook (0x048E38) honours the setting ------------------------
def run_artists_hook(mask, comp, comp_off):
    e, _, query, _ = new_env(comp_off)
    item = mk_item(e, comp)
    sp = e.regs[13]
    e.write32(sp + 0x218, mask)
    e.regs[5], e.regs[6] = query, item
    return e.run(SYM["artists_filter_hook"], stop_addrs={0x048E3C, 0x048F44})


check("Artists index skips a compilation track when On", run_artists_hook(4, True, 0) == 0x048F44)
check("Artists index keeps a normal track when On", run_artists_hook(4, False, 0) == 0x048E3C)
check("Artists index keeps a compilation track when Off", run_artists_hook(4, True, 1) == 0x048E3C)
check("Albums index (mask 2) is never filtered here", run_artists_hook(2, True, 0) == 0x048E3C)

# --- 3. compilations_script: -4 availability, -5 enter ---------------------------
def run_script(op, comp_off, reset_rc=0):
    e, _, query, ui = new_env(comp_off)
    log = []
    e.stubs[0x0BFC14] = lambda em: (log.append("reset"), em.regs.__setitem__(0, reset_rc))[0] and None
    e.stubs[0x0DB440] = lambda em: log.append(("sort", em.regs[1])) and None
    e.regs[0], e.regs[1] = ui, op & 0xFFFFFFFF
    e.run(SYM["compilations_script"])
    return e, query, ui, log, e.regs[0]


_, _, _, _, r = run_script(-4, 0)
check("script -4 reports On", r == 1)
_, _, _, _, r = run_script(-4, 1)
check("script -4 reports Off", r == 0)
e, query, ui, log, r = run_script(-5, 0)
ok = (
    r == 1
    and log == ["reset", ("sort", 3)]
    and e.read16(query + 0x270) == 1
    and e.read16(query + 0x272) == SENTINEL
    and e.read16(query + 0x274) == 0
    and all(e.read32(ui + o) == 0xFFFFFFFF for o in range(0x1500, 0x1514, 4))
    and all(e.read32(ui + o) == 0xFFFFFFFF for o in range(0x1824, 0x183C, 4))
    and e.read8(ui + 0x18A4) == 0
    and e.read8(ui + 0x18A5) == 5
)
check("script -5 resets the query and installs the sentinel artist filter", ok, f"r={r} log={log}")
e, query, _, log, r = run_script(-5, 1)
check("script -5 does nothing when Off", r == 0 and not log and e.read16(query + 0x270) == 0)
e, query, _, log, r = run_script(-5, 0, reset_rc=1)
check("script -5 fails cleanly when the query reset fails", r == 0 and e.read16(query + 0x270) == 0)


# --- 4. Settings get / set --------------------------------------------------------
def settings_env(comp_off):
    e, prefs, query, ui = new_env(comp_off)
    bridge = e.alloc(16)
    e.write32(bridge, prefs)
    settings = e.alloc(0x80)
    e.write32(settings + 0x58, bridge)
    return e, prefs, query, ui, settings


MAIN_MASK = 0xB34
MAIN_BIT = 0x00800000
STOCK_MAIN_DEFAULT = 0x00081201


def run_get(comp_off, prop=0x61C3, mask=STOCK_MAIN_DEFAULT, tag=0x70724944):
    e, prefs, _, _, settings = settings_env(comp_off)
    e.write32(prefs + MAIN_MASK, mask)
    e.regs[1], e.regs[2], e.regs[5] = tag, prop, settings
    stop = e.run(SYM["compilations_settings_get_hook"], stop_addrs={0x070440, 0x0709DC, 0x070A28, 0x070A34})
    return stop, e.regs[11]


check("Settings get shows On (0x27A1) by default", run_get(0) == (0x070440, 0x27A1))
check("Settings get shows Off (0x27A2)", run_get(1) == (0x070440, 0x27A2))
check("Settings get passes other props down the chain", run_get(0, prop=0x61B0)[0] == 0x070A34)


def run_set(comp_off, value, prop=0x61C3, mask=STOCK_MAIN_DEFAULT):
    e, prefs, query, ui, settings = settings_env(comp_off)
    e.write32(prefs + MAIN_MASK, mask)
    log = []
    owner = e.alloc(0x20)
    e.write32(owner + 0x18, ui)
    vt = e.alloc(0x80)
    e.write32(settings, vt)
    notify = 0x00500000
    e.write32(vt + 0x48, (notify - vt) & 0xFFFFFFFF)
    e.stubs[notify] = lambda em: log.append(("notify", em.regs[1], em.regs[2])) and None
    e.stubs[0x0992B0] = lambda em: log.append("dirty") and None
    e.stubs[0x06D27C] = lambda em: em.regs.__setitem__(0, owner)
    e.stubs[0x08C3B8] = lambda em: log.append(("inv_artists", em.regs[0] == query)) and None
    e.stubs[0x0C8358] = lambda em: log.append(("recount", em.regs[0] == ui)) and None
    val = e.alloc(4)
    e.write16(val, value)
    e.regs[0], e.regs[1], e.regs[2], e.regs[3] = settings, 0x70724944, val, prop
    e.run(SYM["compilations_set"])
    if prop == 0x61C7:
        return e.regs[0], e.read32(prefs + MAIN_MASK), e.read8(prefs + PREFS_COMP), log
    return e.regs[0], e.read8(prefs + PREFS_COMP), log


full = ["dirty", ("notify", 0x2A2A2A2A, 0x61C3), ("notify", 0x2A2A2A2A, 0x61C7), ("inv_artists", True)]
check("toggle On -> Off stores bit, notifies and invalidates Artists", run_set(0, 0x283F) == (1, 1, full))
check("toggle Off -> On", run_set(1, 0x283F) == (1, 0, full))
check("explicit Off when already Off is a no-op", run_set(1, 0x27A2) == (1, 1, []))
check("explicit On from Off", run_set(1, 0x27A1) == (1, 0, full))
check("unknown value is rejected", run_set(0, 0x1234) == (0, 0, []))
r, b, _ = run_set(0xFE, 0x283F)
check("other bits of prefs[0xB39] are preserved", (r, b) == (1, 0xFF))

# --- 4b. Settings -> Main Menu -> Compilations (prop 0x61C7, Main Menu mask bit) ----
ON_MASK = STOCK_MAIN_DEFAULT | MAIN_BIT
check("Main Menu item reads Off by default", run_get(0, prop=0x61C7) == (0x070440, 0x27A2))
check("Main Menu item reads On when its mask bit is set", run_get(0, prop=0x61C7, mask=ON_MASK) == (0x070440, 0x27A1))
check(
    "Main Menu item reads Off while the Compilations setting is Off",
    run_get(1, prop=0x61C7, mask=ON_MASK) == (0x070440, 0x27A2),
)
check(
    "Main Menu item answers the 'Str ' tag through the stock string exit",
    run_get(0, prop=0x61C7, mask=ON_MASK, tag=0x53747220) == (0x0709DC, 0x27A1),
)
main_log = ["dirty", ("notify", 0x2A2A2A2A, 0x61C7)]
check(
    "Main Menu toggle Off -> On sets only its bit via the stock mask setter",
    run_set(0, 0x283F, prop=0x61C7) == (1, ON_MASK, 0, main_log),
)
check(
    "Main Menu toggle On -> Off clears only its bit",
    run_set(0, 0x283F, prop=0x61C7, mask=0xFFFFFFFF) == (1, 0xFFFFFFFF & ~MAIN_BIT, 0, main_log),
)
check("Main Menu explicit On when already On is a no-op", run_set(0, 0x27A1, prop=0x61C7, mask=ON_MASK) == (1, ON_MASK, 0, []))
check(
    "Main Menu toggle leaves the Compilations setting byte alone",
    run_set(1, 0x283F, prop=0x61C7)[1:3] == (ON_MASK, 1),
)

e, prefs, query, ui, settings = settings_env(0)
e.write32(prefs + MAIN_MASK, STOCK_MAIN_DEFAULT)
e.stubs[0x0992B0] = lambda em: None
val = e.alloc(4)
e.write16(val, 0x283F)
e.regs[1], e.regs[4], e.regs[5], e.regs[6] = 0x70724944, settings, val, 0x61C7
stop = e.run(0x0C5EA8, stop_addrs={0x0C5EAC})
check(
    "ROM Settings set site 0x0C5EA8 reaches the Main Menu handler",
    stop == 0x0C5EAC and e.regs[8] == 1 and e.read32(prefs + MAIN_MASK) == ON_MASK,
)
e, prefs, _, _, settings = settings_env(0)
e.write32(prefs + MAIN_MASK, ON_MASK)
e.regs[0] = settings
e.run(0x0B8078)  # stock "Reset Main Menu": mask = 0x00081201 via 0x0C4358
check("stock Reset Main Menu turns the Main Menu item Off", e.read32(prefs + MAIN_MASK) == STOCK_MAIN_DEFAULT)

# --- 4c. Built resources ----------------------------------------------------------
import build_enhanced_141 as bld  # noqa: E402

comp = bld.PixoResourceComposer(OSOS)
recs = lambda tag, rid: bld.pixo_records(comp.get(tag, rid))  # noqa: E731
w = bld.word
title = recs("View", 0x3312)[0]
for vid, idx, prop in ((0x3312, 1, 0x3321), (0x3313, 1, 0x5006), (0x3308, 2, 0x3322)):
    r = recs("View", vid)[idx]
    check(
        f"Now Playing View 0x{vid:04X}[{idx}] is a scrolling line with the title's timing",
        len(r) == 0x68 and w(r, 0) == 0x64 and w(r, 4) == 0x3180 and w(r, 12) == prop and r[0x58:] == title[0x58:],
        f"len={len(r):#x} cls={w(r, 4):#x} prop={w(r, 12):#x}",
    )
main = recs("Menu", 0x2512)
check(
    "Main Menu has a Compilations row after Songs (user's order)",
    len(main) == 24 and w(main[5], 32) == 0x25F2 and w(main[6], 32) == 0x61C7 and w(main[6], 20) == 0x61C7
    and w(main[7], 32) == 0x25F6 and comp.get("Str ", 0x61C7) == b"Compilations\x00",
)
mm = recs("Menu", 0x278F)
check(
    "Settings -> Main Menu has a Compilations toggle after Songs",
    len(mm) == 22 and w(mm[5], 24) == 0x25F2 and w(mm[6], 24) == 0x61C7 and w(mm[6], 28) == 0x2780
    and w(mm[6], 12) == 2007 * 4 + 2 and w(mm[7], 24) == 0x25F6
    and comp.get("Str ", 0x61C8) == b"\xc2\xa0Compilations\x00",
)
music = recs("Menu", 0x25EE)
check("the Main Menu row opens the same script as Music -> Compilations",
      len(music) == 11 and w(main[6], 12) == w(music[5], 12) and w(music[5], 20) == 0x61C3)

# --- 4d. Plain On/Off options in prefs[0xB39] (0x61C9 Hold Menu = bit 1, 0x61CA = bit 2) ----
for prop, bit, name in ((0x61C9, 2, "Hold Menu"), (0x61CA, 4, "On-The-Go")):
    check(f"{name} reads On by default", run_get(0, prop=prop) == (0x070440, 0x27A1))
    check(f"{name} reads Off when its bit is set", run_get(bit, prop=prop) == (0x070440, 0x27A2))
    check(f"{name} ignores the other option bits", run_get(0xFF ^ bit, prop=prop) == (0x070440, 0x27A1))
    note = ["dirty", ("notify", 0x2A2A2A2A, prop)]
    if prop == 0x61CA:
        note.append(("recount", True))
    check(f"{name} toggle On -> Off sets only its bit", run_set(1, 0x283F, prop=prop) == (1, 1 | bit, note))
    check(f"{name} toggle Off -> On clears only its bit", run_set(0xFF, 0x283F, prop=prop) == (1, 0xFF ^ bit, note))
    check(f"{name} explicit On when already On is a no-op", run_set(0, 0x27A1, prop=prop) == (1, 0, []))
check("props next to the options still fall through", run_get(0, prop=0x61CC)[0] == 0x070A34
      and run_get(0, prop=0x61C8)[0] == 0x070A34)
for op, bit, name in ((-16, 2, "Hold Menu"), (-17, 4, "On-The-Go")):
    check(f"script {op} reports {name} On", run_script(op, 0xFF ^ bit)[4] == 1)
    check(f"script {op} reports {name} Off", run_script(op, bit)[4] == 0)

T = bld.tcmd_parse(comp.get("TCmd", 0x2380))
FUNCS = {f[0]: f for f in T[6]}
hold = FUNCS[1972][4]
gate = bld.tcmd_method(0xE6, bld.tcmd_int(-16), owner=0x8B9, keep=True)
stock_hold = bytes.fromhex("3b08b83500cb395400003a0001024305")
skip = int.from_bytes(hold[len(gate) + 1:len(gate) + 3], "big")
check(
    "Hold-MENU script asks the Hold Menu setting and falls back to the stock backlight toggle",
    hold.startswith(gate) and hold[len(gate)] == 0x07
    and hold[len(gate) + skip:].rstrip(b"\x00") == stock_hold and len(hold) % 2 == 0,
    hold.hex(),
)
sett = recs("Menu", 0x278D)
hm = [r for r in sett if w(r, 24) == 0x61C9]
check("Settings has one Hold Menu toggle row", len(hm) == 1 and w(hm[0], 12) == 2007 * 4 + 2
      and w(hm[0], 28) == 0x2780 and comp.get("Str ", 0x61C9) == b"Hold Menu\x00")
check("Jack Mode is gone from Settings", not any(w(r, 24) == 0x61D4 for r in sett) and not comp.has_key("Str ", 0x61D4))

# --- 4e. Hold-Select sheets for playlists and artists -----------------------------
row_atom = lambda r: (w(r, 12) - 2) // 4  # noqa: E731
album_sheet, artist_sheet = recs("Menu", 0x61A2), recs("Menu", 0x619D)
check(
    "artist sheet = Play Artist Next / Play Artist Last / Add to On-The-Go, same actions as the album sheet",
    len(artist_sheet) == 3
    and [row_atom(r) for r in artist_sheet] == [row_atom(album_sheet[0]), row_atom(album_sheet[1]), row_atom(album_sheet[-1])]
    and [comp.get("Str ", w(r, 20)) for r in artist_sheet]
    == [b"Play Artist Next\x00", b"Play Artist Last\x00", b"Add to On-The-Go\x00"],
)
check("artist sheet screen points at its menu", w(comp.get("View", 0x619E), 16) == 0x619D
      and comp.get("View", 0x619D) == comp.get("View", 0x278D))
check("playlist sheet (On-The-Go variant) has Play Next / Play Last", len(recs("Menu", 0x619B)) == 2)
check("Artists and Playlists Hold-Select scripts were replaced",
      b"\x58\x48\x00" in FUNCS[1962][4] and b"\x58\x40\x00" in FUNCS[1909][4]
      and len(FUNCS[1962][4]) % 2 == 0)


def run_dispatch(op, artists=10, ctx=0):
    e, _, query, ui = new_env(0)
    e.stubs[0x06E454] = lambda em: em.regs.__setitem__(0, artists)
    e.write32(SYM["g_play_next_ctx"], ctx)
    e.regs[0], e.regs[1] = ui, op & 0xFFFFFFFF
    e.run(SYM["play_next_dispatch"])
    return e.regs[0], e.read32(SYM["g_play_next_ctx"])


r, ctx = run_dispatch(0xFB800000 - 3)
check("artist row 3 is staged as kind 5", r == 1 and ctx & 0x07FFFFFF == (5 << 24) | 3 and ctx >> 31, f"r={r} ctx={ctx:#x}")
check("the All row (0) is refused", run_dispatch(0xFB800000 - 0, ctx=0x80000001) == (0, 0))
check("an artist row past the end is refused", run_dispatch(0xFB800000 - 11, ctx=0x80000001) == (0, 0))

# --- 4f. Editable Main Menu / Music Menu ------------------------------------------
import struct  # noqa: E402

MUSIC_HIDE = 0xB3A


def run_get16(hide, prop, comp_off=0, mask=STOCK_MAIN_DEFAULT):
    e, prefs, _, _, settings = settings_env(comp_off)
    e.write32(prefs + MAIN_MASK, mask)
    e.write16(prefs + MUSIC_HIDE, hide)
    e.regs[1], e.regs[2], e.regs[5] = 0x70724944, prop, settings
    stop = e.run(SYM["compilations_settings_get_hook"], stop_addrs={0x070440, 0x0709DC, 0x070A28, 0x070A34})
    return stop, e.regs[11]


def run_set16(hide, value, prop):
    e, prefs, _, _, settings = settings_env(0)
    e.write16(prefs + MUSIC_HIDE, hide)
    e.write8(prefs + MUSIC_HIDE + 2, 0x5A)
    log = []
    vt = e.alloc(0x80)
    e.write32(settings, vt)
    e.write32(vt + 0x48, (0x00500000 - vt) & 0xFFFFFFFF)
    e.stubs[0x00500000] = lambda em: log.append(("notify", em.regs[2])) and None
    e.stubs[0x0992B0] = lambda em: log.append("dirty") and None
    val = e.alloc(4)
    e.write16(val, value)
    e.regs[0], e.regs[1], e.regs[2], e.regs[3] = settings, 0x70724944, val, prop
    e.run(SYM["compilations_set"])
    return e.regs[0], e.read16(prefs + MUSIC_HIDE), e.read8(prefs + MUSIC_HIDE + 2), e.read8(prefs + PREFS_COMP), log


def add_queue(e, prefs, query, tracks=3):
    """A live playing queue as up_next expects it: audio owns the queue and its current item."""
    audio, queue, root, cur = e.alloc(0x300), e.alloc(0x100), e.alloc(0x40), e.alloc(0x40)
    e.write32(prefs + 0x04, audio)
    e.write32(query + 0x44, queue)
    e.write32(audio + 0x2A4, queue)
    e.write32(audio + 0x2A8, cur)
    e.write32(queue + 0x24, root)
    e.write32(cur, queue)
    e.write16(root + 0x2E, tracks)


def run_visible(item, hide=0, comp_off=0, mask=STOCK_MAIN_DEFAULT, queue=3):
    e, prefs, query, ui = new_env(comp_off)
    e.write32(prefs + MAIN_MASK, mask)
    e.write16(prefs + MUSIC_HIDE, hide)
    if queue is not None:
        add_queue(e, prefs, query, queue)
    e.regs[0], e.regs[1] = ui, (-32 - item) & 0xFFFFFFFF
    e.run(SYM["actions_artist"])
    return e.regs[0]


ok = all(run_get16(0, 0x61D0 + n) == (0x070440, 0x27A1) for n in range(11))
check("every Music Menu item reads On with zeroed prefs", ok)
ok = all(
    run_get16(1 << n, 0x61D0 + n) == (0x070440, 0x27A2) and run_get16(0x7FF ^ (1 << n), 0x61D0 + n) == (0x070440, 0x27A1)
    for n in range(11)
)
check("each Music Menu item reads only its own bit", ok)
check("the prop after the last Music Menu item falls through", run_get16(0, 0x61DB)[0] == 0x070A34)
ok = all(
    run_set16(0, 0x283F, 0x61D0 + n) == (1, 1 << n, 0x5A, 0, ["dirty", ("notify", 0x61D0 + n)])
    and run_set16(0x7FF, 0x283F, 0x61D0 + n)[1] == 0x7FF ^ (1 << n)
    for n in range(11)
)
check("toggling a Music Menu item flips only its bit, marks prefs dirty and notifies", ok)
check("explicit On when already On is a no-op", run_set16(0, 0x27A1, 0x61D4) == (1, 0, 0x5A, 0, []))
check("script: every Music row is shown by default", all(run_visible(n) == 1 for n in range(11)))
check("script: a hidden Music row is not shown, the others are",
      all(run_visible(n, hide=1 << 4) == (0 if n == 4 else 1) for n in range(11)))
check("script: Music -> Compilations also needs the Compilations setting", run_visible(3, comp_off=1) == 0
      and run_visible(2, comp_off=1) == 1)
PQ_BIT = 0x00100000
check("script: Main Menu Compilations follows its mask bit and the setting",
      (run_visible(16), run_visible(16, mask=ON_MASK), run_visible(16, mask=ON_MASK, comp_off=1)) == (0, 1, 0))
check("script: Main Menu Playing Queue follows its mask bit",
      (run_visible(17), run_visible(17, mask=STOCK_MAIN_DEFAULT | PQ_BIT)) == (0, 1))
check("script: Playing Queue rows are hidden while nothing is queued, other rows are not",
      (run_visible(9, queue=None), run_visible(9, queue=0), run_visible(17, mask=STOCK_MAIN_DEFAULT | PQ_BIT, queue=None),
       run_visible(8, queue=None), run_visible(16, mask=ON_MASK, queue=None)) == (0, 0, 0, 1, 1))
check("Settings -> Music Menu -> Playing Queue still reads On with nothing queued",
      run_get16(0, 0x61D9) == (0x070440, 0x27A1))


def run_pl_count(count, comp_byte):
    e, prefs, query, ui = new_env(comp_byte)
    e.write32(query + 0xA80, count)
    e.write32(ui + 0x1514, 0xFFFFFFFF)
    notes = []
    vt = e.alloc(0x80)
    e.write32(ui, vt)
    e.write32(vt + 0x48, (0x00500000 - vt) & 0xFFFFFFFF)
    e.stubs[0x00500000] = lambda em: notes.append((em.regs[1], em.regs[2])) and None
    e.regs[0] = ui
    e.run(0x0C8358)
    return e.read32(ui + 0x1514), notes


vmax = [(0x564D6178, 0x3306)]
check("Playlists list keeps the On-The-Go row when On (5 playlists + master -> 5 rows)", run_pl_count(6, 0) == (5, vmax))
check("Playlists list drops the last (On-The-Go) row when Off", run_pl_count(6, 4) == (4, vmax))
check("Playlists list with only On-The-Go is empty when Off", run_pl_count(2, 4)[0] == 0 and run_pl_count(1, 4)[0] == 0)
check("other option bits do not shorten the Playlists list", run_pl_count(6, 0xFB) == (5, vmax))


def run_otg_add(comp_byte, op=7):
    e, prefs, query, ui = new_env(comp_byte)
    calls = []
    e.stubs[0x0ABD98] = lambda em: (calls.append(em.regs[1]), em.regs.__setitem__(0, 1))[0] and None
    e.regs[0], e.regs[1] = ui, op & 0xFFFFFFFF
    e.run(SYM["play_next_dispatch"])
    return e.regs[0], calls


check("stock Hold-Select add to On-The-Go still works when On", run_otg_add(0) == (1, [7]) and run_otg_add(0, -1) == (1, [0xFFFFFFFF]))
check("stock Hold-Select add to On-The-Go is refused when Off", run_otg_add(4) == (0, []) and run_otg_add(4, -1) == (0, []))
check("Settings -> Main Menu -> Playing Queue reads its mask bit",
      (run_get(0, prop=0x61CB)[1], run_get(0, prop=0x61CB, mask=STOCK_MAIN_DEFAULT | PQ_BIT)[1]) == (0x27A2, 0x27A1))
r = run_set(0, 0x283F, prop=0x61CB)
check("Settings -> Main Menu -> Playing Queue toggles only its mask bit", r[0] == 1, f"{r}")

# Resources: every visibility call must name exactly one row of its menu.
def apply_calls(code, menu):
    """(key, item) for each 1728(key, menu, Q.E6(-32 - item)) call in a script."""
    out, i = [], 0
    head = bld.tcmd_sym(1728) + b"\x39"
    while (i := code.find(head, i)) >= 0:
        j = i + len(head)
        key = int.from_bytes(code[j + 1:j + 3], "big")
        j += 3
        if code[j] == 0x22:
            key, j = -key, j + 1
        if code[j:j + 3] != bld.tcmd_op(0x58, menu):
            i += 1
            continue
        j += 3
        pre = bld.tcmd_sym(0x8B9) + bld.tcmd_op(0x35, 0xE6) + b"\x39"
        assert code[j:j + len(pre)] == pre, code[j:j + 12].hex()
        j += len(pre)
        item = int.from_bytes(code[j + 1:j + 3], "big") - 32
        assert code[j + 3] == 0x22 and code[j + 4:j + 7] == bld.tcmd_op(0x3A, 1)
        assert code[j + 7:j + 11] == bld.tcmd_op(0x3A, 3) + b"\x02", code[j:j + 12].hex()
        out.append((key, item))
        i = j
    return out


key_of = lambda r: struct.unpack_from("<h", r, 20)[0]  # noqa: E731
T = bld.tcmd_parse(comp.get("TCmd", 0x2380))
FUNCS = {f[0]: f for f in T[6]}
MUSIC_ORDER = [9, 0, 1, 2, 4, 3, 6, 7, 5, 8, 10]  # Queue, Playlists, Artists, Albums, Songs, Compilations, ...
calls = apply_calls(FUNCS[1924][4], 0x25EE)
check(
    "Music screen script shows/hides all eleven rows, each by a key naming exactly one row",
    [i for _, i in calls] == list(range(11))
    and all([key_of(r) for r in music].count(k) == 1 for k, _ in calls)
    and [key_of(r) for r in music] == [dict((i, k) for k, i in calls)[i] for i in MUSIC_ORDER],
    f"{calls}",
)
check("Music menu starts with Queue and ends with Audiobooks, Search", w(music[0], 20) == 0x61F3 and w(music[9], 12) == 1918 * 4 + 2
      and w(music[10], 20) == 0x6124 and comp.get("Str ", 0x6124) == b"Search\x00")
calls = apply_calls(FUNCS[1731][4], 0x2512)
check(
    "Main Menu script also shows/hides Compilations and Playing Queue",
    calls == [(0x61C7, 16), (0x61CB, 17)] and all([key_of(r) for r in main].count(k) == 1 for k, _ in calls),
    f"{calls}",
)
c1731 = FUNCS[1731][4]
skip = int.from_bytes(c1731[15:17], "big")
check("Main Menu script's off-screen branch still lands on its return",
      c1731[14] == 0x07 and c1731[14 + skip:].rstrip(b"\x00") == b"\x43\x05", c1731[:20].hex())
check("Main Menu starts with the Queue row, opening the same script as Music's",
      w(main[0], 32) == 0x61CB and w(main[0], 12) == w(music[0], 12)
      and comp.get("Str ", 0x61CB) == b"Queue\x00" and comp.get("Str ", 0x61F3) == b"Queue\x00"
      and comp.get("Str ", 0x61CC) == b"\xc2\xa0Queue\x00")
USER_ORDER = [0x61CB, 0x25F3, 0x2605, 0x25F1, 0x25F5, 0x25F2, 0x61C7, 0x25F6, 0x25F7, 0x260C, 0x2606, 0x6124,
              0x2604, 0x25F8, 0x25FC, 0x25FD, 0x25FE, 0x2600, 0x25FB, 0x2602, 0x2603, 0x260B, 0x25F0, 0xFFBF]
check("Main Menu rows follow the user's order", [w(r, 32) & 0xFFFF for r in main] == USER_ORDER,
      " ".join(f"{w(r, 32) & 0xFFFF:x}" for r in main))
check("Settings -> Main Menu lists its toggles in the same order, Reset Main Menu last",
      [w(r, 24) for r in mm[:-1]] == [0x612B if k == 0x6124 else k for k in USER_ORDER if k not in (0x25FE, 0x25F0, 0xFFBF)]
      and w(mm[-1], 12) == 2051 * 4 + 2)
check("no label still says Playing Queue",
      not any(b"Playing Queue" in comp.get("Str ", k) for k in range(0x6100, 0x6200) if comp.has_key("Str ", k)))
sett = recs("Menu", 0x278D)
idx = [i for i, r in enumerate(sett) if w(r, 20) == 0x61CD]
check("Settings has Music Menu right after Main Menu",
      len(idx) == 1 and w(sett[idx[0] - 1], 12) == 1756 * 4 + 2 and comp.get("Str ", 0x61CD) == b"Music Menu\x00")
mmenu = recs("Menu", 0x61CE)
check(
    "Settings -> Music Menu lists eleven On/Off rows in Music menu order",
    [w(r, 24) for r in mmenu] == [0x61D0 + n for n in MUSIC_ORDER]
    and all(w(r, 12) == 2007 * 4 + 2 and w(r, 28) == 0x2780 for r in mmenu)
    and len({w(r, 32) for r in mmenu}) == 11
    and w(comp.get("View", 0x61DB), 16) == 0x61CE,
)
check(
    "Settings -> Music Menu uses the scrolling list screen (eleven rows do not fit a sheet)",
    len(comp.get("View", 0x61CF)) == len(comp.get("View", 0x2790))
    and w(comp.get("View", 0x61CF), 96) == 0x61DB,
)

# On-The-Go setting: each Options sheet hides/shows its Add to On-The-Go row after presenting.
for view_id, menu_id, row_str in ((0x6190, 0x6192, 0x6197), (0x61A0, 0x61A2, 0x6197), (0x61A6, 0x61A8, 0x6197),
                                  (0x619E, 0x619D, 0x6197), (0x61F8, 0x61F9, 0x61FD), (0x61FA, 0x61FB, 0x61FD)):
    gate = bld.tcmd_call(
        1728, bld.tcmd_int(row_str), bld.tcmd_int(menu_id),
        bld.tcmd_method(0xE6, bld.tcmd_int(-17), owner=0x8B9, keep=True),
    )
    tail = bld.tcmd_call(1718, bld.tcmd_int(view_id)) + gate + b"\x43\x05"
    hits = [a for a, f in FUNCS.items() if f[4].rstrip(b"\x00").endswith(tail)]
    rows = recs("Menu", menu_id)
    check(
        f"sheet Menu 0x{menu_id:04X} gates its single On-The-Go row on the On-The-Go setting",
        len(hits) == 1 and [key_of(r) for r in rows].count(row_str) == 1 and len(FUNCS[hits[0]][4]) % 2 == 0,
        f"hits={hits}",
    )
check("Settings has one On-The-Go toggle row",
      len([r for r in sett if w(r, 24) == 0x61CA]) == 1 and comp.get("Str ", 0x61CA) == b"On-The-Go\x00")

# --- 5. Reachability from the real ROM hook sites through the shared chains ------
e, _, _, _, settings = settings_env(1)
e.regs[1], e.regs[2], e.regs[5] = 0x70724944, 0x61C3, settings
stop = e.run(0x070A30, stop_addrs={0x070440, 0x0709DC, 0x070A28, 0x070A34})
check("ROM Settings get site 0x070A30 reaches the Compilations handler", (stop, e.regs[11]) == (0x070440, 0x27A2))

e, prefs, query, ui, settings = settings_env(0)
owner = e.alloc(0x20)
e.write32(owner + 0x18, ui)
e.stubs[0x0992B0] = lambda em: None
e.stubs[0x06D27C] = lambda em: em.regs.__setitem__(0, owner)
e.stubs[0x08C3B8] = lambda em: None
val = e.alloc(4)
e.write16(val, 0x283F)
e.regs[1], e.regs[4], e.regs[5], e.regs[6] = 0x70724944, settings, val, 0x61C3
stop = e.run(0x0C5EA8, stop_addrs={0x0C5EAC})
check(
    "ROM Settings set site 0x0C5EA8 reaches the Compilations handler",
    stop == 0x0C5EAC and e.regs[8] == 1 and e.read8(prefs + PREFS_COMP) == 1,
)

e, prefs, _, _ = new_env(1)
for off in (0xB21, 0xB23, 0xB38, 0xB3A, 0xB3B, 0xB3C):
    e.write8(prefs + off, 0x5A)
e.write8(prefs + 0xB22, 0x07)
sp = e.regs[13] - 16
for i, v in enumerate((0x11, 0x22, 0x33, ARMv4TEmu.SENTINEL_LR)):
    e.write32(sp + 4 * i, v)
e.regs[13], e.regs[4] = sp, prefs + 8
e.run(0x088CCC)
check(
    "factory reset returns Compilations to On, shows every Music menu item and leaves neighbours alone",
    e.read8(prefs + PREFS_COMP) == 0
    and e.read8(prefs + 0xB22) == 0
    and e.read16(prefs + 0xB3A) == 0
    and all(e.read8(prefs + off) == 0x5A for off in (0xB21, 0xB23, 0xB38)),
    f"b39={e.read8(prefs + PREFS_COMP)}",
)

# --- 9. Letter overlay: artists use the real name, not the article-moved copy -----
def run_letter(shown, real, selector, sort_id=1, host=0):
    e, _, _, _ = new_env()
    trk = e.alloc(0x100)
    e.write32(trk + 0x2C, sort_id)
    e.write8(trk + 0xFC, host)
    bufs = []
    for text in (shown, real):
        buf = e.alloc(2 * len(text) + 2)
        for i, ch in enumerate(text):
            e.write16(buf + 2 * i, ord(ch))
        bufs.append(buf)

    def raw_name(em):
        em.write32(em.regs[1], bufs[1])
        em.write32(em.regs[2], len(real))

    e.stubs[0x074B28] = raw_name
    e.regs[0], e.regs[1], e.regs[2], e.regs[3] = bufs[0], len(shown), trk, selector
    e.run(SYM["letters_track_group"])
    return chr(e.regs[0])


check("overlay: 'La Femme' is L, not F from 'Femme, La'", run_letter("Femme, La", "La Femme", 7) == "L")
check("overlay: 'Los Campesinos!' is L", run_letter("Campesinos!, Los", "Los Campesinos!", 7) == "L")
check("overlay: host Sort Artist still wins", run_letter("Beatles, The", "The Beatles", 7, host=ord("B")) == "B")
check("overlay: artist without an article copy uses its name", run_letter("Ladytron", "Zzz", 7, sort_id=0) == "L")
check("overlay: albums are unaffected", run_letter("Femme, La", "La Femme", 6) == "F")

r_otg = run_set(0, 0x283F, prop=0x61CA)
check("toggling On-The-Go recounts the Playlists rows at once", ("recount", True) in r_otg[-1] if isinstance(r_otg, tuple) else False, str(r_otg)[:120])
r_hm = run_set(0, 0x283F, prop=0x61C9)
check("toggling Hold Menu does not recount playlists", not any(isinstance(x, tuple) and x[0] == "recount" for x in (r_hm[-1] if isinstance(r_hm, tuple) else [])))

# --- 10. Now Playing sheet: Add to On-The-Go -------------------------------------
def run_np_otg(op, comp_byte=0, playing_otg=False, loaded=True, count=5, append_ok=True):
    e, prefs, query, ui = new_env(comp_byte)
    log = []
    lock = e.alloc(16)
    e.write32(query + 0xA70, lock)
    otg, otg_root = e.alloc(0x100), e.alloc(0x40)
    e.write32(otg + 4, 0x706C7374)
    e.write32(otg + 0xC, 7)
    e.write32(otg + 0x24, otg_root)
    e.write16(otg_root + 0x2E, count)
    e.write32(query + 0x48, otg)
    item = 0
    if loaded:
        add_queue(e, prefs, query)
        queue = e.read32(query + 0x44)
        item = e.read32(e.read32(prefs + 4) + 0x2A8)
        if playing_otg:
            for obj, off in ((query, 0x44), (e.read32(prefs + 4), 0x2A4), (item, 0)):
                e.write32(obj + off, otg)
        else:
            e.write32(queue + 4, 0x706C7374)
            e.write32(queue + 0xC, 7)
        e.write32(item + 0x10, 1)
        e.write32(item + 0x20, 1)
    e.stubs[0x093A78] = lambda em: log.append(("lock", em.regs[0] == lock)) and None
    e.stubs[0x0D8170] = lambda em: log.append(("unlock", em.regs[0] == lock)) and None
    e.stubs[0x0D9478] = lambda em: log.append("refresh") and None

    def append(em):
        log.append(("append", em.regs[0] == item, em.regs[1] == otg))
        em.regs[0] = 1 if append_ok else 0

    e.stubs[0x046FAC] = append
    e.regs[0], e.regs[1] = ui, op & 0xFFFFFFFF
    e.run(SYM["compilations_script"])
    return e.regs[0], log, e.read8(prefs + 0xB46)


ok_log = [("lock", True), ("append", True, True), ("unlock", True), "refresh"]
check("Now Playing add: appends the playing song under the lock and marks dirty",
      run_np_otg(-18) == (1, ok_log, 1), str(run_np_otg(-18)))
check("Now Playing add: refused while playing On-The-Go itself",
      run_np_otg(-18, playing_otg=True) == (0, [("lock", True), ("unlock", True)], 0))
check("Now Playing add: refused with nothing loaded",
      run_np_otg(-18, loaded=False) == (0, [("lock", True), ("unlock", True)], 0))
check("Now Playing add: refused when On-The-Go is Off", run_np_otg(-18, comp_byte=4) == (0, [], 0))
check("Now Playing add: refused at 1000 songs", run_np_otg(-18, count=1000)[0] == 0)
check("Now Playing add: a failed append neither marks dirty nor refreshes",
      run_np_otg(-18, append_ok=False) == (0, ok_log[:3], 0))
check("Now Playing row shows when the song can be added", run_np_otg(-19)[0] == 1)
check("Now Playing row hides when On-The-Go is Off", run_np_otg(-19, comp_byte=4)[0] == 0)
check("Now Playing row hides while playing On-The-Go", run_np_otg(-19, playing_otg=True)[0] == 0)
np_menu = recs("Menu", 0x6102)
funcs = {f[0]: f for f in bld.tcmd_parse(comp.get("TCmd", 0x2380))[6]}
np_add_atom = (w(np_menu[-1], 12) - 2) // 4
np_code = funcs[np_add_atom][4]
check("Now Playing sheet ends with an Add to On-The-Go row",
      len(np_menu) == 6 and (w(np_menu[-1], 20) & 0xFFFF) == 0x6197)
check("its script runs op -18 and closes the sheet only on success",
      np_code.startswith(bld.tcmd_sym(0x8B9) + bld.tcmd_op(0x35, 0xE6) + b"\x39" + bld.tcmd_int(-18))
      and bld.tcmd_call(1712, b"\x42") in np_code)
np_gate = bld.tcmd_call(
    1728, bld.tcmd_int(0x6197), bld.tcmd_int(0x6102),
    bld.tcmd_method(0xE6, bld.tcmd_int(-19), owner=0x8B9, keep=True))
check("the Now Playing sheet script hides/shows that row with op -19",
      sum(np_gate in f[4] for f in funcs.values()) == 1)

# --- 10b. Search and the queue screen (ported from upstream v1.3.1) ---------------
SEARCH_BIT = 0x08000000


def search_toggle(mask):
    """Settings -> Main Menu -> Search through the ROM set site; returns the new Main Menu mask."""
    e, prefs, _, _, settings = settings_env(0)
    e.write32(prefs + MAIN_MASK, mask)
    vt = e.alloc(0x80)
    e.write32(settings, vt)
    e.write32(vt + 0x48, (0x00500000 - vt) & 0xFFFFFFFF)
    e.stubs[0x00500000] = lambda em: None
    e.stubs[0x0992B0] = lambda em: None
    val = e.alloc(4)
    e.write16(val, 0x283F)
    e.regs[1], e.regs[4], e.regs[5], e.regs[6] = 0x70724944, settings, val, 0x612B
    e.run(0x0C5EA8, stop_addrs={0x0C5EAC})
    return e.read32(prefs + MAIN_MASK)


ALL_OURS = STOCK_MAIN_DEFAULT | MAIN_BIT | PQ_BIT
check("Search's Main Menu toggle flips only its own bit, leaving Compilations and Queue alone",
      search_toggle(ALL_OURS) == ALL_OURS | SEARCH_BIT and search_toggle(ALL_OURS | SEARCH_BIT) == ALL_OURS,
      hex(search_toggle(ALL_OURS)))
e, prefs, _, _, settings = settings_env(0)
e.write32(prefs + MAIN_MASK, STOCK_MAIN_DEFAULT | SEARCH_BIT)
e.regs[0] = settings
e.run(0x0B8078)
check("stock Reset Main Menu turns Search Off", e.read32(prefs + MAIN_MASK) == STOCK_MAIN_DEFAULT)
check("Main Menu Search row opens the same script as Music -> Search",
      w([r for r in main if w(r, 32) == 0x6124][0], 12) == w(music[10], 12))
check("the Music Menu Search toggle survives the settings chain at the ROM site",
      (lambda env: (env[0].write16(env[1] + MUSIC_HIDE, 1 << 10),
                    env[0].regs.__setitem__(slice(1, 3), [0x70724944, 0x61DA]),
                    env[0].regs.__setitem__(5, env[4]),
                    env[0].run(0x070A30, stop_addrs={0x070440, 0x0709DC, 0x070A28, 0x070A34}),
                    env[0].regs[11]))(settings_env(0))[3:] == (0x070440, 0x27A2))
un_leave = [a for a, f in funcs.items()
            if bld.tcmd_method(0x78, bld.tcmd_sym(a), owner=0x8A9) in funcs[(w(music[0], 12) - 2) // 4][4]]
check("leaving the Queue opened from a menu stops its one-second timer",
      len(un_leave) == 1 and bld.tcmd_call(1802) in funcs[un_leave[0]][4]
      and bld.tcmd_method(0x78, bld.tcmd_sym(un_leave[0]), owner=0x8A9) != bld.tcmd_method(0x78, bld.tcmd_sym(1802), owner=0x8A9))

# --- 11. Optional Jack Mode (only in a build made with jack_resume, e.g. flasher --add) ---
if "jack_resume_set" in SYM:
    def jack_get(byte):
        e, prefs, _, _, settings = settings_env(0)
        e.write8(prefs + 0xB3F, byte)
        e.regs[1], e.regs[2], e.regs[5] = 0x70724944, 0x61DC, settings
        stop = e.run(0x070A30, stop_addrs={0x070440, 0x0709DC, 0x070A28, 0x070A34})
        return stop, e.regs[11]

    def jack_toggle(byte):
        e, prefs, _, _, settings = settings_env(0)
        e.write8(prefs + 0xB3F, byte)
        vt = e.alloc(0x80)
        e.write32(settings, vt)
        e.write32(vt + 0x48, (0x00500000 - vt) & 0xFFFFFFFF)
        e.stubs[0x00500000] = lambda em: None
        e.stubs[0x0992B0] = lambda em: None
        val = e.alloc(4)
        e.write16(val, 0x283F)
        e.regs[1], e.regs[4], e.regs[5], e.regs[6] = 0x70724944, settings, val, 0x61DC
        e.run(0x0C5EA8, stop_addrs={0x0C5EAC})
        return e.read8(prefs + 0xB3F)

    check("Jack Mode reads Pause / Resume / Off through the settings chain",
          [jack_get(b) for b in (0, 1, 2)] == [(0x070440, 0x61DD), (0x070440, 0x61DE), (0x070440, 0x27A2)])
    check("Jack Mode cycles Pause -> Resume -> Off -> Pause", [jack_toggle(b) for b in (0, 1, 2)] == [1, 2, 0])
    check("Jack Mode's ids do not take the Songs toggle (0x61D4)", run_get(0, prop=0x61D4) == (0x070440, 0x27A1))
    check("Settings has a Jack Mode row", sum(w(r, 24) == 0x61DC for r in recs("Menu", 0x278D)) == 1
          and comp.get("Str ", 0x61DC) == b"Jack Mode\x00")
else:
    check("default build has no Jack Mode row", not comp.has_key("Str ", 0x61DC)
          and all(w(r, 24) != 0x61DC for r in recs("Menu", 0x278D)))

print(f"\n{'ALL PASS' if not fails else 'FAILED: ' + ', '.join(fails)}")
sys.exit(1 if fails else 0)
