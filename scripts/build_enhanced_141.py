#!/usr/bin/env python3
"""Modular builder for iPod Mini 2G (Pixo OS 1.4.1) firmware enhancements."""

from __future__ import annotations

import argparse
from collections.abc import Callable
from dataclasses import dataclass, field
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import zipfile

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parent.parent
BASELINES_DIR = ROOT / "baselines"
EXTRACTED_DIR = ROOT / "extracted"
PATCHES_DIR = ROOT / "patches" / "enhanced_141"
BUILD_DIR = ROOT / "build"

DEFAULT_INPUT = BASELINES_DIR / "stock_mdfw.bin"
DEFAULT_OUTPUT = BUILD_DIR / "mini2g_141_enhanced_mdfw.bin"
DEFAULT_OSOS_OUTPUT = BUILD_DIR / "mini2g_141_enhanced_osos.bin"
DEFAULT_FEATURES = (
    "album_view,gapless,menu_scroll,artists_comp,hold_menu,perf_fixes,np_actions,"
    "letters_scroll,scroll_hotpaths,lcd_serialization,about_battery,play_next,queue_actions,browse_actions,"
    "header_battery,hw_tone,artist_chrono,browse_backstack,up_next,playlist_actions,search"
)

SECTOR = 0x200
HEADER_MAGIC_OFFSET = 0x100
HEADER_DIR_INFO_OFFSET = 0x104
DIR_BASE = 0x4200
DIR_SLOTS = 12
DIR_RECORD_SIZE = 40
EMPTY_DIR_SLOT = bytes(36) + b"\xff\xff\xff\xff"
OSOS_ENTRY = 0x4200
AUPD_ENTRY = 0x4228

OSOS_FILE_OFFSET = 0x4600
ORIG_OSOS_LEN = 0x33EC40
ORIG_OSOS_END = OSOS_FILE_OFFSET + ORIG_OSOS_LEN  # 0x343240
ORIG_AUPD_DEV_OFF = 0x343400
ORIG_AUPD_FILE_OFF = 0x343600
ORIG_AUPD_LEN = 0x109448
ORIG_AUPD_END = ORIG_AUPD_FILE_OFF + ORIG_AUPD_LEN  # 0x44CA48
MACPOD_32M_SIZE = 32 * 1024 * 1024
WINPOD_39M_SIZE = 41_094_144
FIXED_PARTITION_MIN_SIZE = 8 * 1024 * 1024
EXPECTED_MDFW_SIZE = MACPOD_32M_SIZE
EXPECTED_AUPD_STORED_CHK = 0x0843617B
EXPECTED_PRE_DPUA_TRAILER = 0x0033EE08

EXPECTED_STOCK_OSOS_SHA256 = (
    "346504450c5201a632cafa38312093fc04b402b4ca37c79d7ca4a4167bb8f34d"
)
EXPECTED_CLEAN_ALBUM_OSOS_SHA256 = (
    "2370c1305b6bef59882edf228508d7e5a6effd79dd09bbe4657732d13f36b726"
)
EXPECTED_STOCK_DPUA_SHA256 = (
    "62fab4bdca7c6645212f11d13152f8350c338c230bf2367ec807da98496437e9"
)
EXPECTED_STOCK_DPUA_SUM = 0x0843617B
EXPECTED_STOCK_DPUA_STORED_CHK = 0x0C13D674
EXPECTED_LEGACY_DPUA_SHA256 = (
    "78a86acdfa62a5121a6dcc4aa3a59e467d4b54940c5b4d604009465e0e91c469"
)
EXPECTED_LEGACY_DPUA_SUM = 0x0C13D674
EXPECTED_LEGACY_DPUA_STORED_CHK = 0x0843617B
EXPECTED_PRE_DPUA_HDR_SHA256 = (
    "3a2ee796f104895eac4cddf44d8263bda5e31d74bd21d97b5f5ed127b74600a0"
)

TEXT_BASE = 0x0033EC3C
TEXT_LIMIT = 0x00390000
BSS_BASE = 0x1452E670
END_MARKER = b"\x55\xaa\x55\xaa"

PIXO_ROOT = 0x1922C4
PIXO_DATA_BASE = 0x1951FC
PIXO_LOCALE_SIZES_OFF = 0x1699D8
PIXO_LOCALE_4CC_OFF = 0x169A20
PIXO_LOCALE_ROOTS_OFF = 0x317D30
PIXO_LOCALE_COUNT = 18
PIXO_TAG_EMIT_ORDER = ("BMap", "View", "Menu", "Str ", "TCmd")
CANONICAL_RESOURCE_STAGE_ORDER = (
    "album_view",
    "menu_scroll",
    "hold_menu",
    "np_actions",
    "about_battery",
    "play_next",
    "queue_actions",
    "browse_actions",
    "header_battery",
    "jack_resume",
    "hw_tone",
    "artist_chrono",
    "artists_comp",
    "browse_backstack",
    "up_next",
    "playlist_actions",
    "display_opts",
    "search",
)
FEATURE_DEPENDENCIES: dict[str, tuple[str, ...]] = {
    "album_view": (),
    "artists_comp": ("np_actions", "header_battery"),
    "scroll_hotpaths": ("letters_scroll",),
    "play_next": (),
    "queue_actions": ("play_next",),
    "playlist_actions": ("queue_actions",),
    "browse_actions": ("queue_actions",),
    "header_battery": (),
    "jack_resume": (),
    "hw_tone": (),
    "artist_chrono": (),
    "browse_backstack": ("np_actions",),
    "up_next": ("np_actions", "play_next"),
    "search": (),
}

STARTUP_PATCHES = (
    (0x0000E8, 0x0033EC40, "osos_total_len"),
    (0x0002E8, 0x0433EC3C, "boot_end_marker_check"),
    (0x0004A8, 0x0433EC3C, "memmap_end_marker"),
    (0x0207A8, 0x000C8104, "scatter_bss_zero_len"),
    (0x0004B0, 0x1452E670, "startup_bss_end"),
)

# Album View UI resource regions in clean_album_osos.bin (must never be overwritten by hooks/inline edits)
ALBUM_VIEW_SPANS = (
    (0x1AEB74, 0x1AEE90),
    (0x1B07B4, 0x1B09EC),
    (0x1B0DB0, 0x1B0E74),
)

CFLAGS_COMMON = (
    "-march=armv4t",
    "-mcpu=arm7tdmi",
    "-marm",
    "-Os",
    "-ffreestanding",
    "-nostdlib",
    "-fno-builtin",
    "-fno-unwind-tables",
    "-fno-asynchronous-unwind-tables",
    "-fno-tree-loop-distribute-patterns",
    "-Wall",
    "-Wextra",
    "-Werror",
)


@dataclass(frozen=True)
class BranchHook:
    offset: int
    expected: int
    symbol: str
    mnemonic: str = "bl"


@dataclass(frozen=True)
class OverlayJump:
    offset: int
    expected_w0: int
    expected_w1: int
    symbol: str


@dataclass(frozen=True)
class InlineBlock:
    offset: int
    asm_path: Path
    expected_words: tuple[int, ...]


@dataclass(frozen=True)
class InsnEdit:
    offset: int
    expected: int
    asm_line: str


@dataclass(frozen=True)
class PtrEdit:
    offset: int
    expected: int
    symbol: str


@dataclass(frozen=True)
class RelVtableEdit:
    offset: int
    vtable_base: int
    expected: int
    symbol: str


@dataclass
class FeatureSpec:
    name: str
    c_sources: tuple[Path, ...] = ()
    asm_sources: tuple[Path, ...] = ()
    include_dirs: tuple[Path, ...] = ()
    defines: tuple[str, ...] = ()
    keep_symbols: tuple[str, ...] = ()
    branch_hooks: tuple[BranchHook, ...] = ()
    overlay_jumps: tuple[OverlayJump, ...] = ()
    inline_blocks: tuple[InlineBlock, ...] = ()
    insn_edits: tuple[InsnEdit, ...] = ()
    ptr_edits: tuple[PtrEdit, ...] = ()
    rel_vtable_edits: tuple[RelVtableEdit, ...] = ()
    defsyms: dict[str, int] = field(default_factory=dict)
    resource_mutator: Callable[["PixoResourceComposer"], dict] | None = None


@dataclass(frozen=True)
class TargetConfig:
    """Hardware, memory-map, Pixo resource, and container descriptor for a target iPod model."""

    name: str
    hw_ver: int
    cpp_define: str
    default_input: Path
    default_output: Path
    default_osos_output: Path
    default_elf: Path
    default_manifest: Path
    default_report: Path
    default_ipsw_member: str
    orig_osos_len: int
    text_base: int
    text_limit: int
    bss_base: int
    bss_heap_guard: int
    iram_base: int
    iram_end: int
    startup_patches: tuple[tuple[int, int, str], ...]
    scatter_bss_off: int
    pixo_root: int
    pixo_data_base: int
    pixo_locale_sizes_off: int
    pixo_locale_4cc_off: int
    pixo_locale_roots_off: int
    pixo_locale_sentinel_ptr: int
    tcmd_base_implicit_off: int
    album_view_spans: tuple[tuple[int, int], ...]
    stock_osos_sha256: str
    clean_album_osos_sha256: str | None
    dpua_variants: tuple[tuple[str, int, str, int, int], ...]
    pre_dpua_trailer: int


TARGETS: dict[str, TargetConfig] = {
    "mini2g": TargetConfig(
        name="mini2g",
        hw_ver=7,
        cpp_define="TARGET_MINI2G",
        default_input=DEFAULT_INPUT,
        default_output=DEFAULT_OUTPUT,
        default_osos_output=DEFAULT_OSOS_OUTPUT,
        default_elf=BUILD_DIR / "enhanced_141.elf",
        default_manifest=BUILD_DIR / "build_manifest.json",
        default_report=BUILD_DIR / "verification_report.md",
        default_ipsw_member="Firmware-7.1.4.1",
        orig_osos_len=ORIG_OSOS_LEN,
        text_base=TEXT_BASE,
        text_limit=TEXT_LIMIT,
        bss_base=BSS_BASE,
        bss_heap_guard=0x145365B0,
        iram_base=0x40000000,
        iram_end=0x40020000,
        startup_patches=STARTUP_PATCHES,
        scatter_bss_off=0x0207A8,
        pixo_root=PIXO_ROOT,
        pixo_data_base=PIXO_DATA_BASE,
        pixo_locale_sizes_off=PIXO_LOCALE_SIZES_OFF,
        pixo_locale_4cc_off=PIXO_LOCALE_4CC_OFF,
        pixo_locale_roots_off=PIXO_LOCALE_ROOTS_OFF,
        pixo_locale_sentinel_ptr=0x00192240,
        tcmd_base_implicit_off=0x1C7C32,
        album_view_spans=ALBUM_VIEW_SPANS,
        stock_osos_sha256=EXPECTED_STOCK_OSOS_SHA256,
        clean_album_osos_sha256=EXPECTED_CLEAN_ALBUM_OSOS_SHA256,
        dpua_variants=(
            (
                "stock_encrypted",
                ORIG_AUPD_LEN,
                EXPECTED_STOCK_DPUA_SHA256,
                EXPECTED_STOCK_DPUA_SUM,
                EXPECTED_STOCK_DPUA_STORED_CHK,
            ),
            (
                "legacy_decrypted",
                ORIG_AUPD_LEN,
                EXPECTED_LEGACY_DPUA_SHA256,
                EXPECTED_LEGACY_DPUA_SUM,
                EXPECTED_LEGACY_DPUA_STORED_CHK,
            ),
        ),
        pre_dpua_trailer=EXPECTED_PRE_DPUA_TRAILER,
    ),
}


def word(buf: bytes | bytearray, off: int) -> int:
    return struct.unpack_from("<I", buf, off)[0]


def pixo_records(blob: bytes) -> list[bytes]:
    """Split a Pixo count-prefixed View/Menu/Control resource into its child records."""
    count = word(blob, 0)
    out: list[bytes] = []
    cur = 4
    for _ in range(count):
        rec_size = 4 + word(blob, cur)
        if rec_size < 16 or rec_size % 4 != 0 or cur + rec_size > len(blob):
            raise ValueError(f"Malformed Pixo child record at +0x{cur:X} (size={rec_size})")
        out.append(blob[cur : cur + rec_size])
        cur += rec_size
    if cur != len(blob):
        raise ValueError(f"Trailing bytes in Pixo resource: parsed {cur} != {len(blob)}")
    return out


def tcmd_op(code: int, value: int) -> bytes:
    return bytes([code]) + struct.pack(">H", value)


def tcmd_int(value: int) -> bytes:
    return tcmd_op(0x58, abs(value)) + (b"\x22" if value < 0 else b"")


def tcmd_sym(value: int) -> bytes:
    return tcmd_op(0x3B, value)


def tcmd_call(command: int, *args: bytes, owner: int | None = None, keep: bool = False) -> bytes:
    target = tcmd_sym(command) if owner is None else (tcmd_sym(owner) + tcmd_op(0x35, command))
    return target + b"\x39" + b"".join(args) + tcmd_op(0x3A, len(args)) + (b"" if keep else b"\x02")


def tcmd_method(selector: int, *args: bytes, owner: int = 0x8A9, keep: bool = False) -> bytes:
    return tcmd_call(selector, *args, owner=owner, keep=keep)


def tcmd_parse(
    blob: bytes,
) -> tuple[int, int, int, int, tuple[int, ...], int, list[tuple[int, int, int, int, bytes]]]:
    """Parse a Pixo 1.4.1 TCmd 0x2380 ScriptVM table."""
    max_atom = word(blob, 0)
    head = 8 + 4 * struct.unpack_from("<H", blob, 6)[0]
    count, explicit = struct.unpack_from("<HH", blob, head)
    explicit_ids = struct.unpack_from(f"<{explicit}H", blob, head + 4)
    table = (head + 4 + explicit * 2 + 3) & ~3
    offsets = struct.unpack_from(f"<{count + 1}I", blob, table)
    body = table + 4 * (count + 1)
    footer = body + offsets[-1]
    if offsets[0] != 0 or footer + 4 > len(blob):
        raise ValueError("Invalid TCmd offset table bounds")
    funcs: list[tuple[int, int, int, int, bytes]] = []
    for begin, end in zip(offsets, offsets[1:]):
        if end - begin < 12 or body + end > len(blob):
            raise ValueError("Invalid TCmd function extent")
        atom, argc, local, stack, size = struct.unpack_from("<5H", blob, body + begin)
        if size % 2 != 0 or size + 12 > end - begin:
            raise ValueError(f"Unaligned/truncated TCmd function atom {atom}")
        funcs.append((atom, argc, local, stack, blob[body + begin + 10 : body + begin + 10 + size]))
    return max_atom, head, count, explicit, explicit_ids, footer, funcs


def tcmd_serialize(
    orig_blob: bytes,
    max_atom: int,
    head: int,
    explicit_ids: tuple[int, ...],
    footer: int,
    funcs: list[tuple[int, int, int, int, bytes]],
) -> bytes:
    """Serialize a modified TCmd 0x2380 blob with even-byte code padding and 4-byte table align."""
    body = bytearray()
    offsets = [0]
    for atom, argc, local, stack, code in funcs:
        padded = code + bytes(len(code) % 2)
        body.extend(struct.pack("<5H", atom, argc, local, stack, len(padded)) + padded + b"\x00\x00")
        offsets.append(len(body))
    header = bytearray(orig_blob[:head])
    struct.pack_into("<I", header, 0, max_atom)
    header.extend(struct.pack("<HH", len(funcs), len(explicit_ids)))
    header.extend(struct.pack(f"<{len(explicit_ids)}H", *explicit_ids))
    header.extend(bytes(-len(header) % 4))
    out = bytes(header) + struct.pack(f"<{len(offsets)}I", *offsets) + bytes(body) + orig_blob[footer:]
    if len(out) % 2 != 0:
        raise ValueError(f"TCmd 0x2380 length must remain even, got {len(out)}")
    return out


def _infer_target_from_osos(stock_osos: bytes) -> TargetConfig:
    for tgt in TARGETS.values():
        if len(stock_osos) == tgt.orig_osos_len:
            return tgt
    return TARGETS["mini2g"]


def validate_tcmd_profile(
    stock_osos: bytes, tcmd_blob: bytes, target: TargetConfig | None = None
) -> None:
    """Validate ScriptVM function/global ranges so script_globals never shadows explicit atoms."""
    tgt = target if target is not None else _infer_target_from_osos(stock_osos)
    base_implicit = struct.unpack_from("<H", stock_osos, tgt.tcmd_base_implicit_off)[0]
    if base_implicit != 1699:
        raise ValueError(
            f"Unexpected 1.4.1 implicit function base @0x{tgt.tcmd_base_implicit_off:X}: {base_implicit}"
        )
    max_atom, _, count, explicit, explicit_ids, footer, funcs = tcmd_parse(tcmd_blob)
    if count < explicit or base_implicit + (count - explicit) != 2217:
        raise ValueError(f"Unexpected TCmd implicit range: count={count}, explicit={explicit}")
    if any(2217 <= atom < 2287 for atom in explicit_ids):
        raise ValueError(f"Explicit ScriptVM function shadows implicit global 2217..2286: {explicit_ids}")
    num_globals, global_zero = struct.unpack_from("<HH", tcmd_blob, footer)
    if (num_globals, global_zero) != (70, 0):
        raise ValueError("Changed ScriptVM global declaration footer (expected (70, 0))")
    implicit_count = count - explicit
    for idx, (atom, _, _, _, code) in enumerate(funcs):
        expected = base_implicit + idx if idx < implicit_count else explicit_ids[idx - implicit_count]
        if atom != expected or len(code) % 2 != 0:
            raise ValueError(f"Invalid TCmd atom/alignment at index {idx}: atom={atom}, exp={expected}")
    expected_max = max([base_implicit + implicit_count + num_globals, *(a + 1 for a in explicit_ids)])
    if max_atom != expected_max:
        raise ValueError(f"Invalid TCmd max_atom={max_atom}, expected {expected_max}")


class PixoResourceComposer:
    """In-memory single-pass Pixo OS resource composer for 1.4.1 (MAIN + 18 locale bundles)."""

    def __init__(self, base_osos: bytes, target: TargetConfig | None = None) -> None:
        self.target = target if target is not None else _infer_target_from_osos(base_osos)
        tgt = self.target
        self.base_osos = base_osos
        data_base = tgt.pixo_root + word(base_osos, tgt.pixo_root + 4)
        if data_base != tgt.pixo_data_base:
            raise ValueError(
                f"Unexpected Pixo data_base 0x{data_base:X}, expected 0x{tgt.pixo_data_base:X}"
            )
        group_count = word(base_osos, tgt.pixo_root + 8)
        self.headers: dict[str, int] = {}
        self.orig_entries: dict[str, dict[int, tuple[int, int]]] = {}
        for i in range(group_count):
            hdr = tgt.pixo_root + 12 + 16 * i
            tag = base_osos[hdr : hdr + 4][::-1].decode("ascii")
            count = word(base_osos, hdr + 4)
            tbl = tgt.pixo_root + word(base_osos, hdr + 12)
            entries: dict[int, tuple[int, int]] = {}
            keys: list[int] = []
            for key, rel_off, size in struct.iter_unpack("<III", base_osos[tbl : tbl + 12 * count]):
                entries[key] = (tgt.pixo_data_base + rel_off, size)
                keys.append(key)
            if keys != sorted(set(keys)):
                raise ValueError(f"Unsorted or duplicate stock Pixo table for {tag!r}")
            self.headers[tag] = hdr
            self.orig_entries[tag] = entries
        self.overrides: dict[str, dict[int, bytes]] = {}
        self.in_place_overrides: dict[tuple[str, int], bytes] = {}
        self.locales: dict[str, dict] = {}
        self._parse_stock_locales(base_osos)
        self.locale_overrides: dict[str, dict[int, bytes]] = {}
        self.change_log: list[dict] = []
        self.meta: dict[str, object] = {}

    def _parse_stock_locales(self, base_osos: bytes) -> None:
        tgt = self.target
        sentinel_4cc = base_osos[
            tgt.pixo_locale_4cc_off + 4 * PIXO_LOCALE_COUNT : tgt.pixo_locale_4cc_off + 4 * (PIXO_LOCALE_COUNT + 1)
        ]
        if sentinel_4cc != b"nil\x00":
            raise ValueError(f"Unexpected locale 4CC terminator: {sentinel_4cc!r}")
        end_ptr = word(base_osos, tgt.pixo_locale_roots_off + 4 * PIXO_LOCALE_COUNT)
        nil_ptr = word(base_osos, tgt.pixo_locale_roots_off + 4 * (PIXO_LOCALE_COUNT + 1))
        if end_ptr != tgt.pixo_locale_sentinel_ptr or nil_ptr != 0:
            raise ValueError(
                f"Unexpected locale root pointer sentinel: (0x{end_ptr:08X}, 0x{nil_ptr:08X})"
            )

        for idx in range(PIXO_LOCALE_COUNT):
            code = base_osos[tgt.pixo_locale_4cc_off + 4 * idx : tgt.pixo_locale_4cc_off + 4 * (idx + 1)][::-1].decode("ascii")
            block_size = word(base_osos, tgt.pixo_locale_sizes_off + 4 * idx)
            lang_root = word(base_osos, tgt.pixo_locale_roots_off + 4 * idx)
            if word(base_osos, lang_root) != 3:
                raise ValueError(f"Unexpected Pixo locale version for {code!r} at 0x{lang_root:06X}")
            lang_data_base = lang_root + word(base_osos, lang_root + 4)
            gcnt = word(base_osos, lang_root + 8)
            str_hdr = None
            orig_entries: dict[int, tuple[int, int]] = {}
            for g in range(gcnt):
                hdr = lang_root + 12 + 16 * g
                tag = base_osos[hdr : hdr + 4][::-1].decode("ascii")
                if tag != "Str ":
                    continue
                count = word(base_osos, hdr + 4)
                sorted_flag = word(base_osos, hdr + 8)
                if sorted_flag != 0:
                    raise ValueError(f"Unexpected non-zero sorted_flag={sorted_flag} in {code!r} Str ")
                tbl = lang_root + word(base_osos, hdr + 12)
                keys: list[int] = []
                for key, rel_off, size in struct.iter_unpack("<III", base_osos[tbl : tbl + 12 * count]):
                    orig_entries[key] = (lang_data_base + rel_off, size)
                    keys.append(key)
                if keys != sorted(set(keys)):
                    raise ValueError(f"Unsorted or duplicate stock Str table in locale {code!r}")
                str_hdr = hdr
                break
            if str_hdr is None:
                raise ValueError(f"Missing Str group in locale {code!r}")
            self.locales[code] = {
                "index": idx,
                "root": lang_root,
                "size": block_size,
                "data_base": lang_data_base,
                "str_header": str_hdr,
                "orig_entries": orig_entries,
            }

    def has_key(self, tag: str, res_id: int) -> bool:
        return res_id in self.overrides.get(tag, {}) or res_id in self.orig_entries[tag]

    def get(self, tag: str, res_id: int) -> bytes:
        if tag in self.overrides and res_id in self.overrides[tag]:
            return self.overrides[tag][res_id]
        if (tag, res_id) in self.in_place_overrides:
            return self.in_place_overrides[(tag, res_id)]
        off, size = self.orig_entries[tag][res_id]
        return self.base_osos[off : off + size]

    def put(self, tag: str, res_id: int, blob: bytes, require_new: bool = False) -> None:
        if tag not in self.headers:
            raise ValueError(f"Unknown Pixo resource group {tag!r}")
        if (tag, res_id) in self.in_place_overrides:
            raise ValueError(f"Resource {tag} 0x{res_id:X} already modified in-place")
        if require_new and self.has_key(tag, res_id):
            raise ValueError(f"Resource {tag} 0x{res_id:X} already exists")
        self.overrides.setdefault(tag, {})[res_id] = bytes(blob)

    def put_in_place(self, tag: str, res_id: int, blob: bytes) -> None:
        """Register an exact-length in-place Pixo resource mutation (zero tail relocation)."""
        if tag not in self.headers:
            raise ValueError(f"Unknown Pixo resource group {tag!r}")
        if res_id not in self.orig_entries[tag]:
            raise ValueError(f"In-place mutation requires existing {tag} 0x{res_id:X}")
        if tag in self.overrides and res_id in self.overrides[tag]:
            raise ValueError(f"Resource {tag} 0x{res_id:X} already overridden in tail")
        _, orig_size = self.orig_entries[tag][res_id]
        if len(blob) != orig_size:
            raise ValueError(
                f"In-place {tag} 0x{res_id:X} size mismatch: {len(blob)} != {orig_size}"
            )
        self.in_place_overrides[(tag, res_id)] = bytes(blob)

    def has_locale(self, locale: str) -> bool:
        return locale in self.locales

    def has_locale_str(self, locale: str, res_id: int) -> bool:
        if locale not in self.locales:
            return False
        return res_id in self.locale_overrides.get(locale, {}) or res_id in self.locales[locale]["orig_entries"]

    def get_locale_str(self, locale: str, res_id: int) -> bytes:
        if locale not in self.locales:
            raise ValueError(f"Unknown locale {locale!r}")
        if locale in self.locale_overrides and res_id in self.locale_overrides[locale]:
            return self.locale_overrides[locale][res_id]
        off, size = self.locales[locale]["orig_entries"][res_id]
        return self.base_osos[off : off + size]

    def put_locale_str(self, locale: str, res_id: int, blob: bytes, require_new: bool = False) -> None:
        if locale not in self.locales:
            raise ValueError(f"Unknown locale {locale!r}")
        if not blob.endswith(b"\x00"):
            raise ValueError(f"Locale {locale!r} Str 0x{res_id:X} must be NUL-terminated")
        blob[:-1].decode("utf-8")
        if require_new and self.has_locale_str(locale, res_id):
            raise ValueError(f"Locale {locale!r} Str 0x{res_id:X} already exists")
        self.locale_overrides.setdefault(locale, {})[res_id] = bytes(blob)

    def has_changes(self) -> bool:
        return (
            any(bool(v) for v in self.overrides.values())
            or any(bool(v) for v in self.locale_overrides.values())
            or bool(self.in_place_overrides)
        )

    def emit(self, extended: bytearray) -> dict:
        """Apply in-place mutations and append mutated payloads/tables with 4-byte alignment."""
        if not self.has_changes():
            return {
                "resource_tail_bytes": 0,
                "in_place": [],
                "groups": {},
                "locales": {},
                "mutations": [],
            }

        tgt = self.target
        in_place_log: list[dict] = []
        for (tag, res_id), blob in sorted(self.in_place_overrides.items()):
            orig_off, orig_size = self.orig_entries[tag][res_id]
            if orig_off + orig_size > tgt.text_base or len(blob) != orig_size:
                raise ValueError(f"Invalid in-place target {tag} 0x{res_id:X} @0x{orig_off:X}")
            extended[orig_off : orig_off + orig_size] = blob
            in_place_log.append({
                "tag": tag,
                "id": f"0x{res_id:X}",
                "offset": f"0x{orig_off:06X}",
                "size": orig_size,
            })

        has_tail = any(bool(v) for v in self.overrides.values()) or any(
            bool(v) for v in self.locale_overrides.values()
        )
        if not has_tail:
            return {
                "resource_tail_bytes": 0,
                "in_place": in_place_log,
                "groups": {},
                "locales": {},
                "mutations": list(self.change_log),
            }

        tail_start = len(extended)
        groups_log: dict[str, dict] = {}
        for tag in PIXO_TAG_EMIT_ORDER:
            mutated = self.overrides.get(tag)
            if not mutated:
                continue
            hdr = self.headers[tag]
            check_album_view_non_collision(hdr, 16, target=tgt)
            entries = dict(self.orig_entries[tag])
            placed_info: dict[str, dict] = {}
            for key in sorted(mutated):
                blob = mutated[key]
                if tag == "TCmd" and len(blob) % 2 != 0:
                    raise ValueError(f"TCmd resource 0x{key:X} has odd length {len(blob)}")
                extended.extend(bytes(-len(extended) % 4))
                at = len(extended)
                if at % 4 != 0:
                    raise ValueError(f"Unaligned payload placement at 0x{at:X}")
                extended.extend(blob)
                entries[key] = (at, len(blob))
                placed_info[f"0x{key:X}"] = {"offset": f"0x{at:06X}", "size": len(blob)}

            extended.extend(bytes(-len(extended) % 4))
            tbl_at = len(extended)
            if tbl_at % 4 != 0:
                raise ValueError(f"Unaligned directory table placement at 0x{tbl_at:X}")
            table_bytes = b"".join(
                struct.pack("<III", key, off - tgt.pixo_data_base, size)
                for key, (off, size) in sorted(entries.items())
            )
            extended.extend(table_bytes)
            struct.pack_into("<I", extended, hdr + 4, len(entries))
            struct.pack_into("<I", extended, hdr + 12, tbl_at - tgt.pixo_root)
            groups_log[tag] = {
                "header": f"0x{hdr:06X}",
                "count": len(entries),
                "table_offset": f"0x{tbl_at:06X}",
                "resources": placed_info,
            }

        locales_log: dict[str, dict] = {}
        for code in sorted(self.locale_overrides, key=lambda c: self.locales[c]["index"]):
            mutated = self.locale_overrides[code]
            if not mutated:
                continue
            loc = self.locales[code]
            hdr = loc["str_header"]
            lang_root = loc["root"]
            lang_data_base = loc["data_base"]
            check_album_view_non_collision(hdr, 16, target=tgt)
            entries = dict(loc["orig_entries"])
            placed_info: dict[str, dict] = {}
            added_keys: list[str] = []
            for key in sorted(mutated):
                blob = mutated[key]
                extended.extend(bytes(-len(extended) % 4))
                at = len(extended)
                if at % 4 != 0:
                    raise ValueError(f"Unaligned locale payload placement at 0x{at:X}")
                extended.extend(blob)
                entries[key] = (at, len(blob))
                key_str = f"0x{key:04X}"
                placed_info[key_str] = {"offset": f"0x{at:06X}", "size": len(blob)}
                added_keys.append(key_str)

            extended.extend(bytes(-len(extended) % 4))
            tbl_at = len(extended)
            if tbl_at % 4 != 0:
                raise ValueError(f"Unaligned locale Str table placement at 0x{tbl_at:X}")
            table_bytes = b"".join(
                struct.pack("<III", key, off - lang_data_base, size)
                for key, (off, size) in sorted(entries.items())
            )
            extended.extend(table_bytes)
            struct.pack_into("<I", extended, hdr + 4, len(entries))
            struct.pack_into("<I", extended, hdr + 12, tbl_at - lang_root)
            locales_log[code] = {
                "index": loc["index"],
                "root": f"0x{lang_root:06X}",
                "data_base": f"0x{lang_data_base:06X}",
                "header": f"0x{hdr:06X}",
                "orig_count": len(loc["orig_entries"]),
                "count": len(entries),
                "table_offset": f"0x{tbl_at:06X}",
                "added_keys": added_keys,
                "resources": placed_info,
            }

        extended.extend(bytes(-len(extended) % 4))
        return {
            "resource_tail_bytes": len(extended) - tail_start,
            "in_place": in_place_log,
            "groups": groups_log,
            "locales": locales_log,
            "mutations": list(self.change_log),
        }


ALBUM_VIEW_SPECS: tuple[tuple[int, int, tuple[tuple[int, int, int, bytes, int, int, tuple[tuple[int, int, int], ...]], ...]], ...] = (
    (
        0x2634,
        2,
        (
            (0, 0x60, 0x3080, b"Cntl", 0x3325, 0x3325, ((0x24, 0x0000000F, 0x00000005),)),
        ),
    ),
    (
        0x2637,
        3,
        (
            (0, 0x4C, 0x1280, b"BMap", 0x25B4, 0x25B4, ((0x24, 0x0000000D, 0x00000003),)),
            (2, 0x4C, 0x1280, b"BMap", 0x25B5, 0x25B5, ((0x24, 0x0000000D, 0x00000003),)),
        ),
    ),
    (
        0x2639,
        3,
        (
            (1, 0x60, 0x3080, b"Cntl", 0x3325, 0x3325, ((0x24, 0x0000000F, 0x00000005),)),
        ),
    ),
    (
        0x263A,
        1,
        (
            (0, 0x5C, 0x4800, b"Cntl", 0x3327, 0x3327, ((0x24, 0x00000008, 0x00000003),)),
        ),
    ),
    (
        0x3308,
        7,
        (
            (
                2,
                0x58,
                0x1580,
                b"Str ",
                0x3366,
                0x3322,
                (
                    (0x0C, 0x00003366, 0x00003322),
                    (0x18, 0x00000200, 0x00000800),
                    (0x20, 0x00000100, 0x80000002),
                    (0x24, 0x00000000, 0x0000002A),
                    (0x2C, 0x00000400, 0x80000002),
                    (0x30, 0x00000001, 0x00000002),
                    (0x38, 0x80000008, 0x80000002),
                    (0x3C, 0x00000009, 0x0000000D),
                    (0x44, 0x80000014, 0x80000002),
                    (0x48, 0x00000000, 0xFFFFFFFE),
                    (0x4C, 0x25540000, 0x257D0000),
                    (0x54, 0x00000000, 0x00000004),
                ),
            ),
            (
                3,
                0x4C,
                0x1280,
                b"BMap",
                0x2624,
                0x2624,
                (
                    (0x20, 0x00000100, 0x80000002),
                    (0x24, 0x00000000, 0x00000004),
                ),
            ),
            (5, 0x50, 0x2F00, b"None", 0xFF3E, 0xFF3E, ((0x24, 0x00000029, 0x00000020),)),
            (6, 0x50, 0x1100, b"None", 0xFF3D, 0xFF3D, ((0x24, 0x00000014, 0x0000000E),)),
        ),
    ),
    (
        0x3312,
        2,
        (
            (0, 0x68, 0x3180, b"Str ", 0x3320, 0x3320, ((0x3C, 0x0000000F, 0x0000000D),)),
            (1, 0x58, 0x1580, b"Str ", 0x3321, 0x3321, ((0x3C, 0x0000000F, 0x0000000D),)),
        ),
    ),
)


def apply_album_view_to_views(
    get_view: Callable[[int], bytes],
    put_view: Callable[[int, bytes], None],
    *,
    revert: bool = False,
) -> list[str]:
    """Apply or revert the 32-byte Now Playing Album View layout across 6 Pixo Views."""
    touched: list[str] = []
    for vid, exp_count, child_specs in ALBUM_VIEW_SPECS:
        blob = get_view(vid)
        recs = [bytearray(r) for r in pixo_records(blob)]
        if len(recs) != exp_count:
            raise ValueError(f"Unexpected View 0x{vid:04X} child count: {len(recs)} != {exp_count}")
        for idx, exp_len, exp_cls, exp_tag, stock_prop, clean_prop, field_edits in child_specs:
            child = recs[idx]
            exp_prop = clean_prop if revert else stock_prop
            if (
                len(child) != exp_len
                or word(child, 4) != exp_cls
                or child[8:12][::-1] != exp_tag
                or word(child, 12) != exp_prop
            ):
                raise ValueError(
                    f"Unexpected View 0x{vid:04X}[{idx}] structure "
                    f"(len=0x{len(child):X}, cls=0x{word(child, 4):X}, "
                    f"tag={child[8:12][::-1]!r}, prop=0x{word(child, 12):X})"
                )
            for off, stock_w, clean_w in field_edits:
                src_w = clean_w if revert else stock_w
                dst_w = stock_w if revert else clean_w
                got_w = word(child, off)
                if got_w != src_w:
                    raise ValueError(
                        f"Unexpected View 0x{vid:04X}[{idx}]+0x{off:02X}: "
                        f"got 0x{got_w:08X}, expected 0x{src_w:08X}"
                    )
                struct.pack_into("<I", child, off, dst_w)
        new_blob = struct.pack("<I", len(recs)) + b"".join(recs)
        if len(new_blob) != len(blob):
            raise ValueError(f"Album View 0x{vid:04X} mutated length changed")
        put_view(vid, new_blob)
        touched.append(f"0x{vid:04X}")
    return touched


# Now Playing text lines that stock leaves static (class 0x15, 0x58-byte record). The title is a
# ScrollingTextView (class 0x31, 0x68-byte record = same layout + tick ms, dwell ms, step px, gap px).
NP_SCROLL_LINES = (
    (0x3312, 1, 0x3321),  # Artist (music)
    (0x3313, 1, 0x5006),  # Artist / show (podcast layout)
    (0x3308, 2, 0x3322),  # Album (line 3)
)
NP_SCROLL_TAIL = (0x8C, 0x1388, 0x04, 0x19)  # stock title: 140 ms, 5000 ms, 4 px, 25 px


def _make_np_lines_scroll(composer: PixoResourceComposer) -> list[str]:
    """Turn the Now Playing artist and album lines into scrolling text like the title line."""
    title = pixo_records(composer.get("View", 0x3312))[0]
    if (
        len(title) != 0x68
        or word(title, 0) != 0x64
        or word(title, 4) != 0x3180
        or tuple(word(title, 0x58 + 4 * i) for i in range(4)) != NP_SCROLL_TAIL
    ):
        raise ValueError("Unexpected stock Now Playing title record (View 0x3312[0])")
    done = []
    for vid, idx, prop in NP_SCROLL_LINES:
        recs = [bytearray(r) for r in pixo_records(composer.get("View", vid))]
        rec = recs[idx]
        if (
            len(rec) != 0x58
            or word(rec, 0) != 0x54
            or word(rec, 4) != 0x1580
            or rec[8:12] != b" rtS"
            or word(rec, 12) != prop
        ):
            raise ValueError(f"Unexpected Now Playing text record View 0x{vid:04X}[{idx}]")
        struct.pack_into("<II", rec, 0, 0x64, 0x3180)
        rec += struct.pack("<4I", *NP_SCROLL_TAIL)
        recs[idx] = rec
        composer.in_place_overrides.pop(("View", vid), None)
        composer.put("View", vid, struct.pack("<I", len(recs)) + b"".join(bytes(r) for r in recs))
        done.append(f"0x{vid:04X}[{idx}]")
    return done


def mutate_album_view_resources(composer: PixoResourceComposer) -> dict:
    """Apply the 32-byte Now Playing Line 3 Album View patch in-place (plus HW-34 View 0x3313 alignment)."""
    views = apply_album_view_to_views(
        lambda vid: composer.get("View", vid),
        lambda vid, blob: composer.put_in_place("View", vid, blob),
        revert=False,
    )
    v3313_aligned = False
    if "enabled_features" in composer.meta:
        v3313 = composer.get("View", 0x3313)
        v3313_recs = [bytearray(r) for r in pixo_records(v3313)]
        if (
            len(v3313_recs) != 2
            or len(v3313_recs[0]) != 0x68
            or word(v3313_recs[0], 4) != 0x3180
            or word(v3313_recs[0], 12) != 0x5001
            or word(v3313_recs[0], 0x3C) != 15
            or len(v3313_recs[1]) != 0x58
            or word(v3313_recs[1], 4) != 0x1580
            or word(v3313_recs[1], 12) != 0x5006
            or word(v3313_recs[1], 0x3C) != 15
        ):
            raise ValueError("Unexpected stock View 0x3313 layout for HW-34 alignment")
        struct.pack_into("<I", v3313_recs[0], 0x3C, 13)
        struct.pack_into("<I", v3313_recs[1], 0x3C, 13)
        composer.put_in_place("View", 0x3313, struct.pack("<I", 2) + bytes(v3313_recs[0]) + bytes(v3313_recs[1]))
        views.append("0x3313")
        v3313_aligned = True
    scrolling = []
    if "enabled_features" in composer.meta:
        scrolling = _make_np_lines_scroll(composer)
    info = {
        "feature": "album_view",
        "views": views,
        "scrolling_lines": scrolling,
        "in_place_bytes": 40 if v3313_aligned else 32,
        "view_3313_aligned": v3313_aligned,
    }
    composer.change_log.append(info)
    return info


def _apply_hw34_atom_1867_fix(composer: PixoResourceComposer) -> None:
    """Patch TCmd Atom 1867 (post-np_actions) to unconditionally select View 0x3312 for Podcast frame-0 alignment."""
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    call_3313 = tcmd_method(0x88, tcmd_int(0x3313), owner=0x8AA)
    call_3312 = tcmd_method(0x88, tcmd_int(0x3312), owner=0x8AA)
    old_branch = (
        tcmd_method(0x137, owner=0x8B9, keep=True)
        + tcmd_op(0x07, 3 + len(call_3313) + 3)
        + call_3313
        + tcmd_op(0x06, 3 + len(call_3312))
        + call_3312
    )
    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    found = False
    for atom, argc, local, stack, code in orig_funcs:
        if atom == 1867:
            if code.count(old_branch) != 1:
                raise ValueError(f"Unexpected TCmd Atom 1867 0x3313/0x3312 branch count {code.count(old_branch)}")
            code = code.replace(old_branch, call_3312, 1)
            found = True
        updated_funcs.append((atom, argc, local, stack, code))
    if not found:
        raise ValueError("Missing TCmd Atom 1867 for HW-34 fix")
    new_tcmd = tcmd_serialize(tcmd_blob, max_atom, head, explicit_ids, footer, updated_funcs)
    validate_tcmd_profile(composer.base_osos, new_tcmd, target=composer.target)
    composer.put("TCmd", 0x2380, new_tcmd)
    composer.change_log.append({"feature": "hw34_atom1867", "tcmd_rewrites": [1867]})


def mutate_menu_scroll_resources(composer: PixoResourceComposer) -> dict:
    """Promote 7 missing 1.4.1 music-list Views to 2-child scrolling selected rows."""
    targets = (
        (0x3301, 0xFFFFFF4D, 0x3367),
        (0x3302, 0xFFFFFF4B, 0x336A),
        (0x3303, 0xFFFFFF41, 0x336B),
        (0x3304, 0xFFFFFF43, 0x336C),
        (0x3305, 0xFFFFFF3F, 0x336D),
        (0x3307, 0xFFFFFF4F, 0x336F),
        (0x330F, 0xFFFFFF55, 0x3374),
    )
    created: list[str] = []
    for idx, (list_id, row_id, label_id) in enumerate(targets):
        new_id = 0x6000 + idx
        parent = composer.get("View", list_id)
        row = composer.get("View", row_id)
        if (len(parent), word(parent, 0), word(parent, 8), word(parent, 16)) != (
            84, 1, 0x1780, row_id & 0xFFFF
        ):
            raise ValueError(f"Unexpected 1.4.1 list View 0x{list_id:04X}")
        children = pixo_records(row)
        selected = bytearray(row[:4])
        promoted = 0
        for child_raw in children:
            child = bytearray(child_raw)
            if word(child, 12) == label_id:
                if (len(child), word(child, 4), word(child, 8)) != (0x58, 0x1580, 0x53747220):
                    raise ValueError(f"Unexpected label 0x{label_id:04X} in View 0x{row_id:08X}")
                struct.pack_into("<II", child, 0, 0x64, 0x3180)
                child.extend(struct.pack("<4I", 140, 1250, 8, 25))
                promoted += 1
            selected.extend(child)
        if promoted != 1:
            raise ValueError(f"Unexpected promoted label count ({promoted}) in 0x{row_id:08X}")
        composer.put("View", new_id, bytes(selected), require_new=True)
        clone = bytearray(parent[4:])
        struct.pack_into("<I", clone, 12, new_id)
        composer.put("View", list_id, struct.pack("<I", 2) + parent[4:] + bytes(clone))
        created.append(f"0x{list_id:04X}->0x{new_id:04X}")
    info = {"feature": "menu_scroll", "lists": created}
    composer.change_log.append(info)
    return info


def mutate_hold_menu_resources(composer: PixoResourceComposer) -> dict:
    """Patch TCmd 0x2380 atom 1972 (0x07B4) to toggle backlight on Main Menu (1734), else goHome."""
    old_code = bytes.fromhex("3b08b83500cb395400003a0001024305")
    new_code = bytes.fromhex(
        "3b08a935007f393b06c63a0001070013"
        "3b08b83500cb395400003a0001024305"
        "3b06b8393b06ab3a000102430500"
    )
    blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, funcs = tcmd_parse(blob)
    patched = False
    new_funcs: list[tuple[int, int, int, int, bytes]] = []
    for atom, argc, local, stack, code in funcs:
        if atom == 1972:
            if code != old_code:
                raise ValueError(f"Unexpected 1.4.1 atom 1972 bytecode: {code.hex()}")
            new_funcs.append((atom, argc, local, stack, new_code))
            patched = True
        else:
            new_funcs.append((atom, argc, local, stack, code))
    if not patched:
        raise ValueError("Missing TCmd 0x2380 atom 1972")
    composer.put("TCmd", 0x2380, tcmd_serialize(blob, max_atom, head, explicit_ids, footer, new_funcs))
    info = {"feature": "hold_menu", "tcmd_atom": 1972}
    composer.change_log.append(info)
    return info


def _append_root_view_row(composer: PixoResourceComposer, template_id: int, new_view_id: int) -> int:
    """Append a row cloned from template_id inside View 0x250D with prop=new_view_id."""
    root_rows = pixo_records(composer.get("View", 0x250D))
    matches = [row for row in root_rows if word(row, 12) == template_id]
    if len(matches) != 1:
        raise ValueError(
            f"Expected 1 View 0x250D row matching 0x{template_id:04X}, found {len(matches)}"
        )
    row = bytearray(matches[0])
    struct.pack_into("<I", row, 12, new_view_id)
    new_count = len(root_rows) + 1
    composer.put("View", 0x250D, struct.pack("<I", new_count) + b"".join(root_rows) + bytes(row))
    return new_count


def _prepend_atom_1776_guard(
    funcs_list: list[tuple[int, int, int, int, bytes]],
    screen_atom: int,
    binds: tuple[tuple[int, int, int], ...],
) -> list[tuple[int, int, int, int, bytes]]:
    """Prepend an isTopScreen(screen_atom) Prev/Next binding guard to stock TCmd Atom 1776 (wake restore)."""
    finish = b"\x43\x05"
    cond = tcmd_method(0x7F, tcmd_sym(screen_atom), owner=0x8A9, keep=True)
    body = b"".join(
        tcmd_method(0x68, tcmd_int(t), tcmd_int(k), tcmd_sym(a), owner=0x8A9)
        for t, k, a in binds
    ) + finish
    guard = cond + tcmd_op(0x07, 3 + len(body)) + body
    out: list[tuple[int, int, int, int, bytes]] = []
    found = False
    for atom, argc, local, stack, code in funcs_list:
        if atom == 1776:
            raw = code[:-1] if (not code.endswith(finish) and code.endswith(finish + b"\x00")) else code
            merged = guard + raw
            if len(merged) % 2:
                merged += b"\x00"
            out.append((atom, argc, local, max(stack, 6), merged))
            found = True
        else:
            out.append((atom, argc, local, stack, code))
    if not found:
        raise ValueError("Missing stock TCmd Atom 1776")
    return out


def _add_menu_screen_views(
    composer: PixoResourceComposer, view_id: int, list_id: int, menu_id: int
) -> None:
    """Clone stock 1.4.1 View 0x2790 + View 0xFFFFFF26 into a new menu screen pair."""
    container = bytearray(composer.get("View", 0x2790))
    if len(container) != 184:
        raise ValueError(f"Unexpected stock View 0x2790 length {len(container)}")
    for at, expected in ((96, 0xFFFFFF24), (116, 0x0000FF24), (124, 0xFFFFFF24)):
        if word(container, at) != expected:
            raise ValueError(
                f"Unexpected stock View 0x2790 word @+{at}: 0x{word(container, at):08X}"
            )
        struct.pack_into("<I", container, at, list_id)
    composer.put("View", view_id, bytes(container), require_new=True)

    list_view = bytearray(composer.get("View", 0xFFFFFF26))
    if (
        len(list_view) != 96
        or word(list_view, 0) != 1
        or word(list_view, 16) != 0x278D
        or word(list_view, 20) != 0x2B00
    ):
        raise ValueError("Unexpected stock View 0xFFFFFF26 layout")
    struct.pack_into("<II", list_view, 16, menu_id, 0xFFFFFFFF)
    composer.put("View", list_id, bytes(list_view), require_new=True)


def _make_action_row(template_row: bytes, atom: int, label_id: int) -> bytes:
    """Clone a 40-byte Pixo Menu row into a plain visible action item."""
    row = bytearray(template_row)
    if len(row) != 40:
        raise ValueError(f"Unexpected Menu row length {len(row)}")
    struct.pack_into("<I", row, 4, 0x20)
    struct.pack_into("<I", row, 12, atom * 4 + 2)
    struct.pack_into("<I", row, 20, label_id)
    struct.pack_into("<I", row, 32, label_id)
    return bytes(row)


def _np_screen_bytecode(target_atom: int, *, call_atom: bool) -> bytes:
    """Build NP_SCREEN bytecode presenting either View 0x6100 directly or OTG_SHOW."""
    present = (
        tcmd_call(target_atom)
        if call_atom
        else tcmd_call(1718, tcmd_int(target_atom))
    )
    return (
        tcmd_call(1744)
        + tcmd_call(1802)
        + tcmd_method(0x88, tcmd_int(0x261D), owner=0x8AA)
        + present
        + b"\x43\x05"
    )


def mutate_np_actions_resources(composer: PixoResourceComposer) -> dict:
    """Compose Hold-Center Now Playing action sheet View/Menu/Str/TCmd resources."""
    root_rows = _append_root_view_row(composer, 0x2790, 0x6100)
    _add_menu_screen_views(composer, 0x6100, 0x6101, 0x6102)

    v278d = composer.get("View", 0x278D)
    v278d_recs = pixo_records(v278d)
    if (
        len(v278d) != 84
        or len(v278d_recs) != 1
        or word(v278d_recs[0], 4) != 0x1780
        or word(v278d_recs[0], 12) != 0xFF1E
    ):
        raise ValueError("Unexpected stock View 0x278D layout")
    composer.put("View", 0x6102, v278d, require_new=True)

    # TCmd 0x2380: dynamically allocate 5 explicit atoms starting at max(max_atom, 2287)
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    base = max(max_atom, 2287)
    np_open, np_screen, np_album, np_artist, np_parents = range(base, base + 5)
    composer.meta["np_screen_atom"] = np_screen
    composer.meta["np_atoms"] = (np_open, np_screen, np_album, np_artist, np_parents)

    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    patched: set[int] = set()
    for atom, argc, local, stack, code in orig_funcs:
        if atom == 1867:
            if (argc, local, stack, len(code)) != (1, 0, 3, 90):
                raise ValueError(
                    f"Unexpected stock TCmd atom 1867 header/size: {(argc, local, stack, len(code))}"
                )
            prepend = tcmd_method(0x68, tcmd_int(2), tcmd_int(0x6F), tcmd_sym(np_open), owner=0x8A9)
            code = prepend + code
            stack = max(stack, 5)
            patched.add(atom)
        elif atom == 1871:
            if (argc, local, stack, len(code)) != (0, 0, 5, 160):
                raise ValueError(
                    f"Unexpected stock TCmd atom 1871 header/size: {(argc, local, stack, len(code))}"
                )
            prepend = tcmd_method(0x69, tcmd_int(2), tcmd_int(0x6F), owner=0x8A9)
            code = prepend + code
            stack = max(stack, 5)
            patched.add(atom)
        updated_funcs.append((atom, argc, local, stack, code))
    if patched != {1867, 1871}:
        raise ValueError(f"Missing expected stock Now Playing TCmd atoms: {sorted(patched)}")

    finish = b"\x43\x05"
    title = lambda key: tcmd_call(1751, tcmd_int(0x80), tcmd_int(key))
    opening = (
        tcmd_call(1882, b"\x42")
        + title(0x6100)
        + tcmd_method(0x74, tcmd_sym(np_screen), owner=0x8A9)
        + tcmd_call(1802)
        + tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)
        + finish
    )
    screen = _np_screen_bytecode(0x6100, call_atom=False)
    parents = (
        tcmd_call(1707)
        + tcmd_call(1864)
        + title(0x6100)
        + tcmd_method(0x74, tcmd_sym(np_screen), owner=0x8A9)
        + finish
    )

    def browse(selector: int, heading: int, destination: int) -> bytes:
        apply_op = tcmd_method(selector, tcmd_int(-3), owner=0x8B9, keep=True)
        show = title(heading) + tcmd_call(destination)
        body = tcmd_call(1720, tcmd_sym(np_parents)) + apply_op + tcmd_op(0x07, 3 + len(show)) + show
        return (
            tcmd_method(selector, tcmd_int(-2), owner=0x8B9, keep=True)
            + tcmd_op(0x07, 3 + len(body))
            + body
            + finish
        )

    added = [
        (np_open, 1, 0, 6, opening),
        (np_screen, 1, 0, 6, screen),
        (np_album, 1, 0, 6, browse(0xE8, 0x6105, 1926)),
        (np_artist, 1, 0, 6, browse(0xE6, 0x6106, 1942)),
        (np_parents, 0, 0, 6, parents),
    ]
    new_explicit = explicit_ids + tuple(range(base, base + 5))
    composer.put(
        "TCmd",
        0x2380,
        tcmd_serialize(tcmd_blob, np_parents + 1, head, new_explicit, footer, updated_funcs + added),
    )

    # Menu 0x6102: Browse Album, Browse Artist, stock Settings Shuffle & Repeat
    music_rows = pixo_records(composer.get("Menu", 0x25EE))
    if not music_rows:
        raise ValueError("Empty stock Menu 0x25EE")
    settings_rows = pixo_records(composer.get("Menu", 0x278D))

    def clone_settings_toggle(prop_id: int) -> bytes:
        matches = [r for r in settings_rows if len(r) == 40 and word(r, 24) == prop_id]
        if len(matches) != 1:
            raise ValueError(
                f"Expected 1 Menu 0x278D row with prop 0x{prop_id:04X}, found {len(matches)}"
            )
        row = bytearray(matches[0])
        if word(row, 4) != 0x26 or word(row, 12) != 2007 * 4 + 2 or word(row, 28) != 0x2780:
            raise ValueError(f"Unexpected Menu 0x278D toggle row for prop 0x{prop_id:04X}")
        struct.pack_into("<I", row, 4, 0x22)
        struct.pack_into("<H", row, 22, 0)
        return bytes(row)

    menu_rows = [
        _make_action_row(music_rows[0], np_album, 0x6103),
        _make_action_row(music_rows[0], np_artist, 0x6104),
        clone_settings_toggle(0x27B5),
        clone_settings_toggle(0x27B9),
    ]
    composer.put(
        "Menu", 0x6102, struct.pack("<I", len(menu_rows)) + b"".join(menu_rows), require_new=True
    )

    for key, text in (
        (0x6100, b"Now Playing\x00"),
        (0x6103, b"Browse Album\x00"),
        (0x6104, b"Browse Artist\x00"),
        (0x6105, b"Album Songs\x00"),
        (0x6106, b"Artist Albums\x00"),
    ):
        composer.put("Str ", key, text, require_new=True)

    info = {
        "feature": "np_actions",
        "root_view_rows": root_rows,
        "views": ["0x6100", "0x6101", "0x6102"],
        "menu": "0x6102",
        "tcmd_prepends": [1867, 1871],
        "tcmd_atoms": [np_open, np_parents],
    }
    composer.change_log.append(info)
    return info


def mutate_about_battery_resources(composer: PixoResourceComposer) -> dict:
    """Compose Str 0x6180 ('Battery') and splice live Battery row [7, 8] into View 0x2633."""
    for k in range(0x6180, 0x6188):
        if any(composer.has_key(tag, k) for tag in ("View", "Menu", "Str ")):
            raise ValueError(f"about_battery key 0x{k:04X} already allocated")

    composer.put("Str ", 0x6180, b"Battery\x00", require_new=True)

    v2633 = composer.get("View", 0x2633)
    recs = pixo_records(v2633)
    if len(v2633) != 1148 or len(recs) != 13:
        raise ValueError(f"Unexpected stock View 0x2633 layout (len={len(v2633)}, count={len(recs)})")
    if len(recs[5]) != 88 or (
        word(recs[5], 0),
        word(recs[5], 4),
        word(recs[5], 8),
        word(recs[5], 12),
        word(recs[5], 16),
        word(recs[5], 24),
        word(recs[5], 0x4C),
    ) != (0x54, 0x1580, 0x53747220, 0x00003343, 0x00003300, 0x01000A00, 0x257E0000):
        raise ValueError("Unexpected stock View 0x2633[5] (Available value) layout")
    if len(recs[6]) != 88 or (
        word(recs[6], 0),
        word(recs[6], 4),
        word(recs[6], 8),
        word(recs[6], 12),
        word(recs[6], 16),
        word(recs[6], 24),
        word(recs[6], 0x4C),
    ) != (0x54, 0x1580, 0x53747220, 0x00000000, 0xFFFFFFFF, 0x01000A00, 0x257CFF2F):
        raise ValueError("Unexpected stock View 0x2633[6] (Available label) layout")

    val_rec = bytearray(recs[5])
    struct.pack_into("<I", val_rec, 12, 0x00006181)
    lbl_rec = bytearray(recs[6])
    struct.pack_into("<I", lbl_rec, 0x4C, 0x257C6180)

    new_recs = recs[:7] + [bytes(val_rec), bytes(lbl_rec)] + recs[7:]
    new_v2633 = struct.pack("<I", len(new_recs)) + b"".join(new_recs)
    if len(new_v2633) != 1324 or len(new_recs) != 15:
        raise ValueError(f"Unexpected mutated View 0x2633 size {len(new_v2633)}")
    composer.put("View", 0x2633, new_v2633)

    info = {
        "feature": "about_battery",
        "view": "0x2633",
        "view_children": len(new_recs),
        "str_id": "0x6180",
        "prop_id": "0x6181",
    }
    composer.change_log.append(info)
    return info


def mutate_play_next_resources(composer: PixoResourceComposer) -> dict:
    """Compose track-list Hold-Center Play Next action sheets (0x6190..0x619A) & TCmd hooks."""
    for k in range(0x6190, 0x61A0):
        if any(composer.has_key(tag, k) for tag in ("View", "Menu", "Str ")):
            raise ValueError(f"play_next resource key 0x{k:04X} already allocated")

    # 1. Root View 0x250D + Views 0x6190..0x6195 + marquee View 0x6199
    _append_root_view_row(composer, 0x2790, 0x6190)
    root_rows = _append_root_view_row(composer, 0x2790, 0x6193)
    _add_menu_screen_views(composer, 0x6190, 0x6191, 0x6192)
    _add_menu_screen_views(composer, 0x6193, 0x6194, 0x6195)

    v278d = composer.get("View", 0x278D)
    v278d_recs = pixo_records(v278d)
    if (
        len(v278d) != 84
        or len(v278d_recs) != 1
        or len(v278d_recs[0]) != 80
        or word(v278d_recs[0], 4) != 0x1780
        or word(v278d_recs[0], 12) != 0xFF1E
    ):
        raise ValueError("Unexpected stock View 0x278D layout for play_next")
    composer.put("View", 0x6192, v278d, require_new=True)

    vff1e_recs = pixo_records(composer.get("View", 0xFFFFFF1E))
    if len(vff1e_recs) != 3:
        raise ValueError(f"Unexpected stock View 0xFFFFFF1E child count {len(vff1e_recs)}")
    label = bytearray(vff1e_recs[2])
    if (
        len(label) != 0x58
        or word(label, 0) != 0x54
        or word(label, 4) != 0x1580
        or word(label, 8) != 0x53747220
        or word(label, 12) != 0x301
    ):
        raise ValueError("Unexpected View 0xFFFFFF1E child[2] layout for play_next")
    struct.pack_into("<II", label, 0, 0x64, 0x3180)
    label.extend(struct.pack("<4I", 140, 1250, 8, 25))
    v6199 = struct.pack("<I", 3) + vff1e_recs[0] + vff1e_recs[1] + bytes(label)
    if len(v6199) != 272:
        raise ValueError(f"Unexpected View 0x6199 size {len(v6199)}")
    composer.put("View", 0x6199, v6199, require_new=True)

    selected_child = bytearray(v278d_recs[0])
    struct.pack_into("<I", selected_child, 12, 0x6199)
    list_2child = struct.pack("<I", 2) + v278d_recs[0] + bytes(selected_child)
    composer.put("View", 0x6195, list_2child, require_new=True)

    # 2. TCmd 0x2380: allocate 6 explicit atoms and rewrite Hold-Center Atoms 1917, 1930, 1931
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    base = max(max_atom, 2287)
    pn_screen, pn_otg_screen, pn_exec, pn_play, pn_add, pn_remove = range(base, base + 6)
    composer.meta["play_next_atoms"] = (
        pn_screen,
        pn_otg_screen,
        pn_exec,
        pn_play,
        pn_add,
        pn_remove,
    )

    finish = b"\x43\x05"
    title = lambda key: tcmd_call(1751, tcmd_int(0x80), tcmd_int(key))
    sel_ee = lambda arg, keep=False: tcmd_method(0xEE, arg, owner=0x8B9, keep=keep)
    cond_ge0 = tcmd_op(0x56, 0) + b"\x3e\x17"

    def stage_and_open(kind: int, screen_atom: int) -> bytes:
        encoded = tcmd_int(-16 - kind) + tcmd_op(0x56, 0) + tcmd_int(2) + b"\x18\x1c"
        open_seq = (
            title(0x6190)
            + tcmd_method(0x74, tcmd_sym(screen_atom), owner=0x8A9)
            + tcmd_call(1802)
        )
        return sel_ee(encoded, keep=True) + tcmd_op(0x07, 3 + len(open_seq)) + open_seq

    bind_release_noop = tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)
    read_selected_row = (
        tcmd_method(0xA8, owner=0x8AA, keep=True) + tcmd_op(0x57, 0) + b"\x51"
    )
    f4_check = tcmd_method(0xF4, tcmd_op(0x56, 0), owner=0x8B9, keep=True)

    b0 = stage_and_open(0, pn_screen)
    b1 = stage_and_open(1, pn_screen)
    b2 = stage_and_open(2, pn_otg_screen)

    new_1917 = (
        read_selected_row
        + cond_ge0
        + tcmd_op(0x45, 3 + len(f4_check))
        + f4_check
        + tcmd_op(0x07, 3 + len(b2))
        + b2
        + bind_release_noop
        + finish
    )
    inner_1930 = (
        read_selected_row
        + cond_ge0
        + tcmd_op(0x07, 3 + len(b0))
        + b0
    )
    new_1930 = (
        tcmd_method(0x11D, owner=0x8B9, keep=True)
        + tcmd_op(0x07, 3 + len(inner_1930))
        + inner_1930
        + bind_release_noop
        + finish
    )
    new_1931 = (
        read_selected_row
        + cond_ge0
        + tcmd_op(0x07, 3 + len(b1))
        + b1
        + bind_release_noop
        + finish
    )

    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    rewritten: set[int] = set()
    for atom, argc, local, stack, code in orig_funcs:
        if atom == 1917:
            if (argc, local, stack, len(code)) != (1, 1, 5, 76):
                raise ValueError(
                    f"Unexpected stock TCmd atom 1917 header/size: {(argc, local, stack, len(code))}"
                )
            updated_funcs.append((atom, 1, 1, 6, new_1917))
            rewritten.add(atom)
        elif atom == 1930:
            if (argc, local, stack, len(code)) != (1, 1, 5, 90):
                raise ValueError(
                    f"Unexpected stock TCmd atom 1930 header/size: {(argc, local, stack, len(code))}"
                )
            updated_funcs.append((atom, 1, 1, 6, new_1930))
            rewritten.add(atom)
        elif atom == 1931:
            if (argc, local, stack, len(code)) != (1, 1, 5, 76):
                raise ValueError(
                    f"Unexpected stock TCmd atom 1931 header/size: {(argc, local, stack, len(code))}"
                )
            updated_funcs.append((atom, 1, 1, 6, new_1931))
            rewritten.add(atom)
        else:
            updated_funcs.append((atom, argc, local, stack, code))
    if rewritten != {1917, 1930, 1931}:
        raise ValueError(f"Missing expected stock Track-List TCmd atoms: {sorted(rewritten)}")

    ok_pop = tcmd_call(1712, b"\x42") + finish
    exec_code = (
        sel_ee(tcmd_op(0x54, 0), keep=True)
        + tcmd_op(0x07, 3 + len(ok_pop))
        + ok_pop
        + title(0x619A)
        + finish
    )
    play_code = tcmd_call(pn_exec, tcmd_int(-2)) + finish
    add_code = tcmd_call(pn_exec, tcmd_int(-3)) + finish
    rem_ok = (
        tcmd_sym(0x08AC)
        + tcmd_op(0x57, 0)
        + b"\x51"
        + b"\x6c\x08\xac\x42\x6d\x08\xac\x02"
        + tcmd_method(0x79, owner=0x8A9)
        + tcmd_method(0x79, owner=0x8A9)
        + tcmd_call(1751, tcmd_int(0x3300), tcmd_int(0x331A))
        + tcmd_call(1911)
        + b"\x6c\x08\xac"
        + tcmd_op(0x56, 0)
        + b"\x6d\x08\xac\x02"
        + finish
    )
    remove_code = (
        sel_ee(tcmd_int(-4), keep=True)
        + tcmd_op(0x07, 3 + len(rem_ok))
        + rem_ok
        + title(0x619A)
        + finish
    )

    added = [
        (pn_screen, 1, 0, 6, _np_screen_bytecode(0x6190, call_atom=False)),
        (pn_otg_screen, 1, 0, 6, _np_screen_bytecode(0x6193, call_atom=False)),
        (pn_exec, 1, 0, 6, exec_code),
        (pn_play, 1, 0, 6, play_code),
        (pn_add, 1, 0, 6, add_code),
        (pn_remove, 1, 1, 6, remove_code),
    ]
    new_explicit = explicit_ids + tuple(range(base, base + 6))
    composer.put(
        "TCmd",
        0x2380,
        tcmd_serialize(tcmd_blob, pn_remove + 1, head, new_explicit, footer, updated_funcs + added),
    )

    # 3. Menus 0x6192 & 0x6195
    music_rows = pixo_records(composer.get("Menu", 0x25EE))
    if not music_rows:
        raise ValueError("Empty stock Menu 0x25EE")
    m6192_rows = [
        _make_action_row(music_rows[0], pn_play, 0x6196),
        _make_action_row(music_rows[0], pn_add, 0x6197),
    ]
    m6195_rows = [
        _make_action_row(music_rows[0], pn_play, 0x6196),
        _make_action_row(music_rows[0], pn_remove, 0x6198),
    ]
    composer.put("Menu", 0x6192, struct.pack("<I", 2) + b"".join(m6192_rows), require_new=True)
    composer.put("Menu", 0x6195, struct.pack("<I", 2) + b"".join(m6195_rows), require_new=True)

    # 4. MAIN Str entries
    for key, text in (
        (0x6190, b"Options\x00"),
        (0x6196, b"Play Next\x00"),
        (0x6197, b"Add to On-The-Go\x00"),
        (0x6198, b"Remove from On-The-Go\x00"),
        (0x619A, b"Unavailable\x00"),
    ):
        composer.put("Str ", key, text, require_new=True)

    info = {
        "feature": "play_next",
        "root_view_rows": root_rows,
        "views": ["0x6190", "0x6191", "0x6192", "0x6193", "0x6194", "0x6195", "0x6199"],
        "menus": ["0x6192", "0x6195"],
        "tcmd_rewrites": [1917, 1930, 1931],
        "tcmd_atoms": [pn_screen, pn_remove],
    }
    composer.change_log.append(info)
    return info

def mutate_queue_actions_resources(composer: PixoResourceComposer) -> dict:
    """Compose Play Last & Album-list Hold-Center action sheet (0x61A0..0x61A5) & TCmd Atom 1946."""
    for k in range(0x61A0, 0x61A6):
        if any(composer.has_key(tag, k) for tag in ("View", "Menu", "Str ")):
            raise ValueError(f"queue_actions resource key 0x{k:04X} already allocated")
    if "play_next_atoms" not in composer.meta:
        raise ValueError("queue_actions requires play_next resource state (play_next_atoms)")
    _, _, pn_exec, pn_play, pn_add, pn_remove = composer.meta["play_next_atoms"]

    # 1. Root View 0x250D + Album Options Views 0x61A0..0x61A2
    root_rows = _append_root_view_row(composer, 0x2790, 0x61A0)
    _add_menu_screen_views(composer, 0x61A0, 0x61A1, 0x61A2)
    v278d = composer.get("View", 0x278D)
    v278d_recs = pixo_records(v278d)
    if (
        len(v278d) != 84
        or len(v278d_recs) != 1
        or len(v278d_recs[0]) != 80
        or word(v278d_recs[0], 4) != 0x1780
        or word(v278d_recs[0], 12) != 0xFF1E
    ):
        raise ValueError("Unexpected stock View 0x278D layout for queue_actions")
    composer.put("View", 0x61A2, v278d, require_new=True)

    # 2. TCmd 0x2380: allocate qa_album_screen & qa_play_last; rewrite Album-list Atom 1946
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    base = max(max_atom, 2287)
    qa_album_screen, qa_play_last = base, base + 1
    composer.meta["queue_actions_atoms"] = (qa_album_screen, qa_play_last)

    finish = b"\x43\x05"
    title = lambda key: tcmd_call(1751, tcmd_int(0x80), tcmd_int(key))
    sel_ee = lambda arg, keep=False: tcmd_method(0xEE, arg, owner=0x8B9, keep=keep)
    cond_ge0 = tcmd_op(0x56, 0) + b"\x3e\x17"
    cond_eq0 = tcmd_op(0x56, 0) + b"\x3e\x12"
    read_selected_row = (
        tcmd_method(0xA8, owner=0x8AA, keep=True) + tcmd_op(0x57, 0) + b"\x51"
    )
    bind_release_noop = tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)

    encoded = tcmd_int(-16 - 3) + tcmd_op(0x56, 0) + tcmd_int(2) + b"\x18\x1c"
    open_seq = (
        title(0x6190)
        + tcmd_method(0x74, tcmd_sym(qa_album_screen), owner=0x8A9)
        + tcmd_call(1802)
    )
    b3 = sel_ee(encoded, keep=True) + tcmd_op(0x07, 3 + len(open_seq)) + open_seq

    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    rewrote_1946 = False
    for atom, argc, local, stack, code in orig_funcs:
        if atom == 1946:
            if (argc, local, stack, len(code)) != (1, 2, 5, 112) or code[110:] != finish:
                raise ValueError(
                    f"Unexpected stock TCmd atom 1946 header/size: {(argc, local, stack, len(code))}"
                )
            stock_all_otg = code[57:110]
            composer.meta["qa_stock_all_otg"] = stock_all_otg
            then_all = stock_all_otg + tcmd_op(0x06, 3 + len(b3))
            if_all_else_album = cond_eq0 + tcmd_op(0x07, 3 + len(then_all)) + then_all + b3
            inner_ge0 = (
                read_selected_row
                + cond_ge0
                + tcmd_op(0x07, 3 + len(if_all_else_album))
                + if_all_else_album
            )
            new_1946 = (
                tcmd_method(0x11D, owner=0x8B9, keep=True)
                + tcmd_op(0x07, 3 + len(inner_ge0))
                + inner_ge0
                + bind_release_noop
                + finish
            )
            updated_funcs.append((atom, 1, 2, 6, new_1946))
            rewrote_1946 = True
        else:
            updated_funcs.append((atom, argc, local, stack, code))
    if not rewrote_1946:
        raise ValueError("Missing stock Album-list TCmd atom 1946")

    added = [
        (qa_album_screen, 1, 0, 6, _np_screen_bytecode(0x61A0, call_atom=False)),
        (qa_play_last, 1, 0, 6, tcmd_call(pn_exec, tcmd_int(-5)) + finish),
    ]
    new_explicit = explicit_ids + (qa_album_screen, qa_play_last)
    composer.put(
        "TCmd",
        0x2380,
        tcmd_serialize(tcmd_blob, qa_play_last + 1, head, new_explicit, footer, updated_funcs + added),
    )

    # 3. Expand Menu 0x6192 & 0x6195 to 3 rows (Play Next, Play Last, Add/Remove OTG) & create Menu 0x61A2
    music_rows = pixo_records(composer.get("Menu", 0x25EE))
    if not music_rows:
        raise ValueError("Empty stock Menu 0x25EE")
    m6192_rows = [
        _make_action_row(music_rows[0], pn_play, 0x6196),
        _make_action_row(music_rows[0], qa_play_last, 0x61A3),
        _make_action_row(music_rows[0], pn_add, 0x6197),
    ]
    m6195_rows = [
        _make_action_row(music_rows[0], pn_play, 0x6196),
        _make_action_row(music_rows[0], qa_play_last, 0x61A3),
        _make_action_row(music_rows[0], pn_remove, 0x6198),
    ]
    m61a2_rows = [
        _make_action_row(music_rows[0], pn_play, 0x61A4),
        _make_action_row(music_rows[0], qa_play_last, 0x61A5),
        _make_action_row(music_rows[0], pn_add, 0x6197),
    ]
    composer.put("Menu", 0x6192, struct.pack("<I", 3) + b"".join(m6192_rows))
    composer.put("Menu", 0x6195, struct.pack("<I", 3) + b"".join(m6195_rows))
    composer.put("Menu", 0x61A2, struct.pack("<I", 3) + b"".join(m61a2_rows), require_new=True)

    # 4. MAIN Str entries
    for key, text in (
        (0x61A3, b"Play Last\x00"),
        (0x61A4, b"Play Album Next\x00"),
        (0x61A5, b"Play Album Last\x00"),
    ):
        composer.put("Str ", key, text, require_new=True)

    info = {
        "feature": "queue_actions",
        "root_view_rows": root_rows,
        "views": ["0x61A0", "0x61A1", "0x61A2"],
        "menus": ["0x6192", "0x6195", "0x61A2"],
        "tcmd_rewrites": [1946],
        "tcmd_atoms": [qa_album_screen, qa_play_last],
    }
    composer.change_log.append(info)
    return info


def mutate_playlist_actions_resources(composer: PixoResourceComposer) -> dict:
    """Compose Music->Playlists Hold-Center Options action sheet (0x619B..0x619C) & Atom 1909."""
    for k in range(0x619B, 0x61A0):
        for tag in ("View", "Menu", "Str "):
            if composer.has_key(tag, k):
                raise ValueError(f"playlist_actions key {tag} 0x{k:04X} already allocated")
    if "play_next_atoms" not in composer.meta:
        raise ValueError("playlist_actions requires play_next resource state (play_next_atoms)")
    pn_screen = composer.meta["play_next_atoms"][0]

    # 1. Menu 0x619B (2 rows: Play Next, Play Last — omitting Add to On-The-Go for active OTG row)
    m6192_rows = pixo_records(composer.get("Menu", 0x6192))
    if len(m6192_rows) != 3:
        raise ValueError(f"Expected 3-row Menu 0x6192 for playlist_actions, found {len(m6192_rows)}")
    composer.put("Menu", 0x619B, struct.pack("<I", 2) + m6192_rows[0] + m6192_rows[1], require_new=True)

    # 2. Root View 0x250D + Views 0x619C (clone of 0x261A) & 0x619B (clone of 0x278D)
    root_rows = _append_root_view_row(composer, 0x2790, 0x619C)
    v261a = bytearray(composer.get("View", 0x261A))
    if (
        len(v261a) != 96
        or word(v261a, 0) != 1
        or word(v261a, 8) != 0x1800
        or struct.unpack_from("<3I", v261a, 32) != (0, 0x80000002, 1)
    ):
        raise ValueError("Unexpected stock View 0x261A layout for playlist_actions")
    struct.pack_into("<II", v261a, 16, 0x619B, 0xFFFFFFFF)
    composer.put("View", 0x619C, bytes(v261a), require_new=True)

    v278d = composer.get("View", 0x278D)
    v278d_recs = pixo_records(v278d)
    if (
        len(v278d) != 84
        or len(v278d_recs) != 1
        or len(v278d_recs[0]) != 80
        or word(v278d_recs[0], 4) != 0x1780
        or word(v278d_recs[0], 12) != 0xFF1E
    ):
        raise ValueError("Unexpected stock View 0x278D layout for playlist_actions")
    composer.put("View", 0x619B, v278d, require_new=True)

    # 2b. Artist Options sheet: Menu/View 0x619D (Play Artist Next / Last, Add to On-The-Go)
    #     shown by container View 0x619E.
    m61a2_rows = pixo_records(composer.get("Menu", 0x61A2))
    if len(m61a2_rows) not in (3, 4):
        raise ValueError(f"Unexpected album Options Menu 0x61A2 ({len(m61a2_rows)} rows)")
    artist_rows = [
        _make_action_row(m6192_rows[0], (word(m61a2_rows[0], 12) - 2) // 4, 0x619E),
        _make_action_row(m6192_rows[0], (word(m61a2_rows[1], 12) - 2) // 4, 0x619F),
        m61a2_rows[-1],
    ]
    composer.put("Menu", 0x619D, struct.pack("<I", 3) + b"".join(artist_rows), require_new=True)
    _append_root_view_row(composer, 0x2790, 0x619E)
    v619e = bytearray(composer.get("View", 0x261A))
    struct.pack_into("<II", v619e, 16, 0x619D, 0xFFFFFFFF)
    composer.put("View", 0x619E, bytes(v619e), require_new=True)
    composer.put("View", 0x619D, v278d, require_new=True)
    composer.put("Str ", 0x619E, b"Play Artist Next\x00", require_new=True)
    composer.put("Str ", 0x619F, b"Play Artist Last\x00", require_new=True)

    # 3. TCmd 0x2380: allocate pa_otg_pl_screen and rewrite Atom 1909 (0x0775)
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    pa_otg_pl_screen = max(max_atom, 2287)
    pa_artist_screen = pa_otg_pl_screen + 1
    composer.meta["playlist_actions_atoms"] = (pa_otg_pl_screen, pa_artist_screen)

    finish = b"\x43\x05"
    title = lambda key: tcmd_call(1751, tcmd_int(0x80), tcmd_int(key))
    sel_ee = lambda arg, keep=False: tcmd_method(0xEE, arg, owner=0x8B9, keep=keep)
    read_selected_row = (
        tcmd_method(0xA8, owner=0x8AA, keep=True) + tcmd_op(0x57, 0) + b"\x51"
    )
    cond_ge0 = tcmd_op(0x56, 0) + b"\x3e\x17"
    encoded_pl = tcmd_int(0x4000) + tcmd_int(12) + b"\x18\x22" + tcmd_op(0x56, 0) + b"\x1c"
    stage_call = sel_ee(encoded_pl, keep=True) + tcmd_op(0x57, 1) + b"\x51"
    push_pn = tcmd_method(0x74, tcmd_sym(pn_screen), owner=0x8A9)
    push_otg = tcmd_method(0x74, tcmd_sym(pa_otg_pl_screen), owner=0x8A9)
    then_otg = push_otg + tcmd_op(0x06, 3 + len(push_pn))
    choose_screen = (
        tcmd_op(0x56, 1)
        + tcmd_int(2)
        + b"\x12"
        + tcmd_op(0x07, 3 + len(then_otg))
        + then_otg
        + push_pn
    )
    open_seq = title(0x6190) + choose_screen + tcmd_call(1802)
    stage_and_open = stage_call + tcmd_op(0x56, 1) + tcmd_op(0x07, 3 + len(open_seq)) + open_seq
    bind_release_noop = tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)
    new_1909 = (
        read_selected_row
        + cond_ge0
        + tcmd_op(0x07, 3 + len(stage_and_open))
        + stage_and_open
        + bind_release_noop
        + finish
    )

    # Artists list Hold-Center (stock atom 1962: add the artist to On-The-Go) -> Options sheet.
    encoded_artist = tcmd_int(0x4800) + tcmd_int(12) + b"\x18\x22" + tcmd_op(0x56, 0) + b"\x1c"
    artist_open = (
        title(0x6190)
        + tcmd_method(0x74, tcmd_sym(pa_artist_screen), owner=0x8A9)
        + tcmd_call(1802)
    )
    artist_stage = sel_ee(encoded_artist, keep=True) + tcmd_op(0x07, 3 + len(artist_open)) + artist_open
    artist_inner = (
        read_selected_row
        + tcmd_op(0x56, 0)
        + b"\x3c\x00\x01\x13"
        + tcmd_op(0x07, 3 + len(artist_stage))
        + artist_stage
    )
    new_1962 = (
        tcmd_method(0x11D, owner=0x8B9, keep=True)
        + tcmd_op(0x07, 3 + len(artist_inner))
        + artist_inner
        + bind_release_noop
        + finish
    )

    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    rewrote_1909 = False
    rewrote_1962 = False
    for atom, argc, local, stack, code in orig_funcs:
        if atom == 1962:
            if (argc, local, stack, len(code)) != (1, 2, 5, 112) or code[110:] != finish:
                raise ValueError(
                    f"Unexpected stock Artist-list TCmd atom 1962 header/size: {(argc, local, stack, len(code))}"
                )
            updated_funcs.append((atom, 1, 2, 6, new_1962))
            rewrote_1962 = True
        elif atom == 1909:
            if (argc, local, stack, len(code)) != (1, 2, 5, 116) or code[114:] != finish:
                raise ValueError(
                    f"Unexpected stock Playlist-list TCmd atom 1909 header/size: {(argc, local, stack, len(code))}"
                )
            updated_funcs.append((atom, 1, 2, 6, new_1909))
            rewrote_1909 = True
        else:
            updated_funcs.append((atom, argc, local, stack, code))
    if not rewrote_1909 or not rewrote_1962:
        raise ValueError("Missing stock Playlist-list atom 1909 or Artist-list atom 1962")

    added = [
        (pa_otg_pl_screen, 1, 0, 6, _np_screen_bytecode(0x619C, call_atom=False)),
        (pa_artist_screen, 1, 0, 6, _np_screen_bytecode(0x619E, call_atom=False)),
    ]
    new_explicit = explicit_ids + (pa_otg_pl_screen, pa_artist_screen)
    composer.put(
        "TCmd",
        0x2380,
        tcmd_serialize(
            tcmd_blob,
            pa_artist_screen + 1,
            head,
            new_explicit,
            footer,
            updated_funcs + added,
        ),
    )

    info = {
        "feature": "playlist_actions",
        "root_view_rows": root_rows,
        "views": ["0x619B", "0x619C"],
        "menus": ["0x619B"],
        "tcmd_rewrites": [1909],
        "tcmd_atoms": [pa_otg_pl_screen],
    }
    composer.change_log.append(info)
    return info


def mutate_browse_actions_resources(composer: PixoResourceComposer) -> dict:
    """Compose Track/OTG/Album Browse Album & Browse Artist sheets (0x61A6..0x61AC) & TCmd atoms."""
    for k in range(0x61A6, 0x61B0):
        if any(composer.has_key(tag, k) for tag in ("View", "Menu", "Str ")):
            raise ValueError(f"browse_actions resource key 0x{k:04X} already allocated")

    # Dynamically resolve play_next / queue_actions atoms from existing Menu & TCmd resources
    m6192_rows = pixo_records(composer.get("Menu", 0x6192))
    m6195_rows = pixo_records(composer.get("Menu", 0x6195))
    if len(m6192_rows) != 3 or len(m6195_rows) != 3:
        raise ValueError(
            f"Unexpected Menu 0x6192 ({len(m6192_rows)}) or 0x6195 ({len(m6195_rows)}) row count for browse_actions"
        )
    def _row_atom(row_blob: bytes) -> int:
        val = word(row_blob, 12)
        if (val & 3) != 2:
            raise ValueError(f"Unexpected encoded Menu row atom value 0x{val:X}")
        return (val - 2) // 4

    pn_play = _row_atom(m6192_rows[0])
    qa_play_last = _row_atom(m6192_rows[1])
    pn_add = _row_atom(m6192_rows[2])
    pn_remove = _row_atom(m6195_rows[2])

    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    func_map = {atom: (argc, local, stack, code) for atom, argc, local, stack, code in orig_funcs}
    if 1931 not in func_map:
        raise ValueError("Missing TCmd atom 1931 for browse_actions")
    code_1931 = func_map[1931][3]
    push_prefix = tcmd_sym(0x8A9) + tcmd_op(0x35, 0x74) + b"\x39\x3b"
    p_idx = code_1931.find(push_prefix)
    if p_idx < 0 or p_idx + len(push_prefix) + 2 > len(code_1931):
        raise ValueError("Could not resolve pn_screen from TCmd atom 1931")
    pn_screen = struct.unpack_from(">H", code_1931, p_idx + len(push_prefix))[0]

    # 1. Root View 0x250D + Music Track Options Views 0x61A6..0x61A8
    root_rows = _append_root_view_row(composer, 0x2790, 0x61A6)
    _add_menu_screen_views(composer, 0x61A6, 0x61A7, 0x61A8)
    v278d = composer.get("View", 0x278D)
    v278d_recs = pixo_records(v278d)
    if (
        len(v278d) != 84
        or len(v278d_recs) != 1
        or len(v278d_recs[0]) != 80
        or word(v278d_recs[0], 4) != 0x1780
        or word(v278d_recs[0], 12) != 0xFF1E
    ):
        raise ValueError("Unexpected stock View 0x278D layout for browse_actions")
    composer.put("View", 0x61A8, v278d, require_new=True)

    # 2. TCmd 0x2380: allocate 4 explicit atoms & rewrite Atom 1930 only (1917, 1931, 1946 untouched)
    base = max(max_atom, 2287)
    ba_track_screen, ba_unwind_music, ba_browse_album, ba_browse_artist = range(base, base + 4)
    composer.meta["browse_actions_atoms"] = (
        ba_track_screen,
        ba_unwind_music,
        ba_browse_album,
        ba_browse_artist,
    )

    finish = b"\x43\x05"
    title = lambda key: tcmd_call(1751, tcmd_int(0x80), tcmd_int(key))
    sel_ee = lambda arg, keep=False: tcmd_method(0xEE, arg, owner=0x8B9, keep=keep)
    bind_release_noop = tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)
    read_selected_row = (
        tcmd_method(0xA8, owner=0x8AA, keep=True) + tcmd_op(0x57, 0) + b"\x51"
    )
    cond_ge0 = tcmd_op(0x56, 0) + b"\x3e\x17"

    encoded_k0 = tcmd_int(-16) + tcmd_op(0x56, 0) + tcmd_int(2) + b"\x18\x1c"
    push_pod = tcmd_method(0x74, tcmd_sym(pn_screen), owner=0x8A9)
    push_mus = (
        tcmd_method(0x74, tcmd_sym(ba_track_screen), owner=0x8A9)
        + tcmd_op(0x06, 3 + len(push_pod))
    )
    branch_mus_pod = (
        tcmd_op(0x56, 1)
        + tcmd_int(2)
        + b"\x12"
        + tcmd_op(0x07, 3 + len(push_mus))
        + push_mus
        + push_pod
    )
    open_seq = title(0x6190) + branch_mus_pod + tcmd_call(1802)
    stage_k0 = (
        sel_ee(encoded_k0, keep=True)
        + tcmd_op(0x57, 1)
        + b"\x51"
        + tcmd_op(0x56, 1)
        + tcmd_op(0x07, 3 + len(open_seq))
        + open_seq
    )
    inner_1930 = read_selected_row + cond_ge0 + tcmd_op(0x07, 3 + len(stage_k0)) + stage_k0
    new_1930 = (
        tcmd_method(0x11D, owner=0x8B9, keep=True)
        + tcmd_op(0x07, 3 + len(inner_1930))
        + inner_1930
        + bind_release_noop
        + finish
    )

    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    rewrote_1930 = False
    for atom, argc, local, stack, code in orig_funcs:
        if atom == 1930:
            if (argc, local, stack, len(code)) != (1, 1, 6, 118):
                raise ValueError(
                    f"Unexpected play_next TCmd atom 1930 header/size: {(argc, local, stack, len(code))}"
                )
            updated_funcs.append((atom, 1, 2, 6, new_1930))
            rewrote_1930 = True
        else:
            updated_funcs.append((atom, argc, local, stack, code))
    if not rewrote_1930:
        raise ValueError("Missing TCmd atom 1930")

    fb_unwind = tcmd_call(1707) + tcmd_call(1923)
    direct_unwind = tcmd_call(1714, tcmd_sym(1924)) + tcmd_op(0x06, 3 + len(fb_unwind))
    unwind_code = (
        tcmd_method(0x7E, tcmd_sym(1924), owner=0x8A9, keep=True)
        + tcmd_op(0x07, 3 + len(direct_unwind))
        + direct_unwind
        + fb_unwind
        + finish
    )

    def _browse_atom_code(preflight_op: int, hdr_str: int, dest_atom: int) -> bytes:
        err_tail = title(0x619A) + finish
        ok_body = title(hdr_str) + tcmd_call(dest_atom) + finish
        apply_step = sel_ee(tcmd_int(-8), keep=True) + tcmd_op(0x07, 3 + len(ok_body)) + ok_body
        pre_ok = tcmd_call(1720, tcmd_sym(ba_unwind_music)) + apply_step
        return sel_ee(tcmd_int(preflight_op), keep=True) + tcmd_op(0x07, 3 + len(pre_ok)) + pre_ok + err_tail

    added = [
        (ba_track_screen, 1, 0, 6, _np_screen_bytecode(0x61A6, call_atom=False)),
        (ba_unwind_music, 0, 0, 6, unwind_code),
        (ba_browse_album, 1, 0, 6, _browse_atom_code(-6, 0x61AB, 1926)),
        (ba_browse_artist, 1, 0, 6, _browse_atom_code(-7, 0x61AC, 1942)),
    ]
    new_explicit = explicit_ids + tuple(range(base, base + 4))
    composer.put(
        "TCmd",
        0x2380,
        tcmd_serialize(tcmd_blob, ba_browse_artist + 1, head, new_explicit, footer, updated_funcs + added),
    )

    # 3. Create Menu 0x61A8 (5 rows) and expand Menu 0x6195 (3->5 rows) & Menu 0x61A2 (3->4 rows)
    music_rows = pixo_records(composer.get("Menu", 0x25EE))
    if not music_rows:
        raise ValueError("Empty stock Menu 0x25EE")
    m61a8_rows = [
        _make_action_row(music_rows[0], pn_play, 0x6196),
        _make_action_row(music_rows[0], qa_play_last, 0x61A3),
        _make_action_row(music_rows[0], ba_browse_album, 0x61A9),
        _make_action_row(music_rows[0], ba_browse_artist, 0x61AA),
        _make_action_row(music_rows[0], pn_add, 0x6197),
    ]
    m6195_rows = [
        _make_action_row(music_rows[0], pn_play, 0x6196),
        _make_action_row(music_rows[0], qa_play_last, 0x61A3),
        _make_action_row(music_rows[0], ba_browse_album, 0x61A9),
        _make_action_row(music_rows[0], ba_browse_artist, 0x61AA),
        _make_action_row(music_rows[0], pn_remove, 0x6198),
    ]
    m61a2_rows = [
        _make_action_row(music_rows[0], pn_play, 0x61A4),
        _make_action_row(music_rows[0], qa_play_last, 0x61A5),
        _make_action_row(music_rows[0], ba_browse_artist, 0x61AA),
        _make_action_row(music_rows[0], pn_add, 0x6197),
    ]
    composer.put("Menu", 0x61A8, struct.pack("<I", 5) + b"".join(m61a8_rows), require_new=True)
    composer.put("Menu", 0x6195, struct.pack("<I", 5) + b"".join(m6195_rows))
    composer.put("Menu", 0x61A2, struct.pack("<I", 4) + b"".join(m61a2_rows))

    # 4. MAIN Str entries
    for key, text in (
        (0x61A9, b"Browse Album\x00"),
        (0x61AA, b"Browse Artist\x00"),
        (0x61AB, b"Album Songs\x00"),
        (0x61AC, b"Artist Albums\x00"),
    ):
        composer.put("Str ", key, text, require_new=True)

    info = {
        "feature": "browse_actions",
        "root_view_rows": root_rows,
        "views": ["0x61A6", "0x61A7", "0x61A8"],
        "menus": ["0x61A8", "0x6195", "0x61A2"],
        "tcmd_rewrites": [1930],
        "tcmd_atoms": [ba_track_screen, ba_browse_artist],
    }
    composer.change_log.append(info)
    return info


def _encode_bmap_2bpp(rows: tuple[str, ...]) -> bytes:
    """Encode an ASCII-art (' ', '.', ':', '#') 2-bpp MSB-first Pixo BMap resource."""
    h = len(rows)
    w = len(rows[0])
    row_bytes = ((w * 2 + 31) // 32) * 4
    px_map = {" ": 0, ".": 1, ":": 2, "#": 3}
    data = bytearray(h * row_bytes)
    for y, r in enumerate(rows):
        if len(r) != w:
            raise ValueError(f"BMap row {y} width {len(r)} != {w}")
        for x, ch in enumerate(r):
            v = px_map[ch]
            data[y * row_bytes + (x >> 2)] |= v << (6 - 2 * (x & 3))
    hdr = struct.pack("<IIIIHHII", 0, 0, h, w, row_bytes, 2, 0, len(data))
    return hdr + bytes(data)


def mutate_header_battery_resources(
    composer: PixoResourceComposer, with_about_battery: bool | None = None
) -> dict:
    """Compose 33x10 View 0x334A[21..23] (0x61B6..0x61B8 + 0x61B1), Settings Menu 0x278D row (0x61B0), and conditional About dedup (0x61B2..0x61B5)."""
    for k in range(0x61B0, 0x61B9):
        if any(composer.has_key(tag, k) for tag in ("BMap", "View", "Menu", "Str ")):
            raise ValueError(f"header_battery resource key 0x{k:04X} already allocated")

    if with_about_battery is None:
        with_about_battery = "about_battery" in set(composer.meta.get("enabled_features", ()))

    # 1. MAIN Str 0x61B0 ('Battery %')
    composer.put("Str ", 0x61B0, b"Battery %\x00", require_new=True)

    # 2. Widen View 0x334A to 33x10 (x=104..137) in all 4 parent header views & keep View 0x4B80[5] clear
    for pvid, cidx in ((0x261D, 3), (0x2883, 2), (0x4482, 2), (0x4B80, 4)):
        pv = composer.get("View", pvid)
        precs = [bytearray(r) for r in pixo_records(pv)]
        if word(precs[cidx], 12) != 0x334A or struct.unpack_from("<3I", precs[cidx], 40) != (0, 0x80000004, 25):
            raise ValueError(f"Unexpected View 0x{pvid:04X}[{cidx}] 0x334A bounds")
        struct.pack_into("<I", precs[cidx], 48, 33)
        if pvid == 0x4B80:
            if (
                word(precs[5], 12) != 0x4B8B
                or struct.unpack_from("<3I", precs[5], 40) != (0, 0x80000002, 61)
                or struct.unpack_from("<3I", precs[5], 64) != (0, 0x80000004, 48)
            ):
                raise ValueError("Unexpected View 0x4B80[5] (0x4B8B) layout")
            struct.pack_into("<I", precs[5], 72, 41)
        composer.put("View", pvid, struct.pack("<I", len(precs)) + b"".join(precs))

    # 3. Three 8x10 2-bpp BMap resources (0x61B6=battery, 0x61B7=lightning bolt, 0x61B8=power plug)
    bmap_art = {
        0x61B6: (
            "  ####  ",
            " ###### ",
            " #    # ",
            " # ## # ",
            " # ## # ",
            " # ## # ",
            " # ## # ",
            " # ## # ",
            " #    # ",
            " ###### ",
        ),
        0x61B7: (
            "  .#### ",
            "  :###  ",
            " .###.  ",
            " :## ...",
            ".#######",
            ":######.",
            "   .##. ",
            "   ##.  ",
            "  .#    ",
            "  #.    ",
        ),
        0x61B8: (
            "  #  #  ",
            "  #  #  ",
            " ###### ",
            " ###### ",
            " ###### ",
            "  ####  ",
            "   ##   ",
            "   ##   ",
            "   ##   ",
            "   ##   ",
        ),
    }
    for bid, rows in bmap_art.items():
        composer.put("BMap", bid, _encode_bmap_2bpp(rows), require_new=True)

    # 4. View 0x334A: right-align [0..20] at L=+8 (x=112..137) and append composite children [21..23] (0x61B6..0x61B8)
    v334a = composer.get("View", 0x334A)
    v334a_recs = [bytearray(r) for r in pixo_records(v334a)]
    if len(v334a) != 1648 or len(v334a_recs) != 21:
        raise ValueError(f"Unexpected stock View 0x334A layout (len={len(v334a)}, count={len(v334a_recs)})")
    bmap_tpl = bytes(v334a_recs[4])
    diag_rec = bytes(v334a_recs[20])
    if (
        len(bmap_tpl) != 76
        or word(bmap_tpl, 4) != 0x1280
        or bmap_tpl[8:12][::-1] != b"BMap"
        or len(diag_rec) != 88
        or (
            word(diag_rec, 0),
            word(diag_rec, 4),
            word(diag_rec, 8),
            word(diag_rec, 12),
            word(diag_rec, 16),
            word(diag_rec, 24),
            word(diag_rec, 0x4C),
        ) != (0x54, 0x1580, 0x53747220, 0x00003349, 0x00003300, 0x01000200, 0x257D0000)
    ):
        raise ValueError("Unexpected stock View 0x334A child template layout")

    for rec in v334a_recs:
        if struct.unpack_from("<3I", rec, 40) != (0, 0x80000002, 0):
            raise ValueError("Unexpected stock View 0x334A child L anchor")
        struct.pack_into("<I", rec, 48, 8)

    pct_sub = bytearray(diag_rec)
    struct.pack_into("<I", pct_sub, 12, 0x000061B1)
    struct.pack_into("<I", pct_sub, 24, 0x01000A00)
    struct.pack_into("<3i", pct_sub, 28, 0, -0x7FFFFFFE, 1)
    struct.pack_into("<3i", pct_sub, 40, 0, -0x7FFFFFFE, 0)
    struct.pack_into("<3i", pct_sub, 52, 0, -0x7FFFFFFE, 0)
    struct.pack_into("<3i", pct_sub, 64, 0, -0x7FFFFFFE, -9)
    struct.pack_into("<3I", pct_sub, 0x4C, 0x25470000, 0, 0)

    v261d_recs = pixo_records(composer.get("View", 0x261D))
    comp_tpl = bytearray(v261d_recs[4])
    if len(comp_tpl) != 80 or word(comp_tpl, 4) != 0x1100:
        raise ValueError("Unexpected stock cls=0x1100 template in View 0x261D[4]")

    comp_recs: list[bytes] = []
    for vid in (0x61B6, 0x61B7, 0x61B8):
        icon_sub = bytearray(bmap_tpl)
        struct.pack_into("<I", icon_sub, 12, vid)
        struct.pack_into("<I", icon_sub, 24, 0x00000A00)
        struct.pack_into("<3i", icon_sub, 28, 0, -0x7FFFFFFE, 0)
        struct.pack_into("<3i", icon_sub, 40, 0, -0x7FFFFFFE, 25)
        struct.pack_into("<3i", icon_sub, 52, 0, -0x7FFFFFFE, 0)
        struct.pack_into("<3i", icon_sub, 64, 0, -0x7FFFFFFE, 0)
        composer.put("View", vid, struct.pack("<I", 2) + bytes(pct_sub) + bytes(icon_sub), require_new=True)

        crec = bytearray(comp_tpl)
        struct.pack_into("<I", crec, 12, vid)
        struct.pack_into("<i", crec, 16, -1)
        struct.pack_into("<I", crec, 24, 0x00000200)
        struct.pack_into("<3i", crec, 28, 0, -0x7FFFFFFE, 0)
        struct.pack_into("<3i", crec, 40, 0, -0x7FFFFFFE, 0)
        struct.pack_into("<3i", crec, 52, 0, -0x7FFFFFFE, 0)
        struct.pack_into("<3i", crec, 64, 0, -0x7FFFFFFE, 0)
        comp_recs.append(bytes(crec))

    new_v334a = struct.pack("<I", 24) + b"".join(bytes(r) for r in v334a_recs) + b"".join(comp_recs)
    if len(new_v334a) != 1888:
        raise ValueError(f"Unexpected mutated View 0x334A size {len(new_v334a)}")
    composer.put("View", 0x334A, new_v334a)

    # 3. Settings Menu 0x278D: insert 0x61B0 toggle row immediately after Contrast
    rows = pixo_records(composer.get("Menu", 0x278D))
    contrast_idxs = [
        i
        for i, r in enumerate(rows)
        if len(r) == 40 and word(r, 24) == 0x27B3 and word(r, 32) == 0x0000FF9E
    ]
    repeat_matches = [r for r in rows if len(r) == 40 and word(r, 24) == 0x27B9]
    if len(contrast_idxs) != 1 or len(repeat_matches) != 1:
        raise ValueError(
            f"Unexpected Settings Menu 0x278D layout (contrast={contrast_idxs}, repeat={len(repeat_matches)})"
        )
    template = repeat_matches[0]
    if (word(template, 4), word(template, 8), word(template, 12), word(template, 28)) != (
        0x26,
        0x1B42,
        2007 * 4 + 2,
        0x2780,
    ):
        raise ValueError("Unexpected Settings Menu 0x278D Repeat template row")

    hb_row = bytearray(template)
    for off, val in ((16, 0), (20, 0x61B0), (24, 0x61B0), (32, 0x61B0)):
        struct.pack_into("<I", hb_row, off, val)
    insert_at = contrast_idxs[0] + 1
    new_rows = rows[:insert_at] + [bytes(hb_row)] + rows[insert_at:]
    composer.put("Menu", 0x278D, struct.pack("<I", len(new_rows)) + b"".join(new_rows))

    info: dict[str, object] = {
        "feature": "header_battery",
        "view_334a_children": 24,
        "bmap_ids": ["0x61B6", "0x61B7", "0x61B8"],
        "composite_views": ["0x61B6", "0x61B7", "0x61B8"],
        "menu_278d_row_index": insert_at,
        "menu_278d_rows": len(new_rows),
        "str_id": "0x61B0",
        "prop_id": "0x61B1",
        "with_about_battery": bool(with_about_battery),
    }

    # 4. Conditional zero-gap About deduplication (only when about_battery is also enabled)
    if with_about_battery:
        s2633_off, s2633_sz = composer.orig_entries["View"][0x2633]
        stock_v2633 = composer.base_osos[s2633_off : s2633_off + s2633_sz]
        if len(stock_v2633) != 1148 or word(stock_v2633, 0) != 13:
            raise ValueError(f"Unexpected pristine stock View 0x2633 layout (len={len(stock_v2633)})")
        composer.put("View", 0x61B5, stock_v2633, require_new=True)

        vff39 = composer.get("View", 0xFFFFFF39)
        ff39_recs = pixo_records(vff39)
        if (
            len(vff39) != 164
            or len(ff39_recs) != 2
            or word(ff39_recs[0], 12) != 0x2633
            or word(ff39_recs[1], 12) != 0xFF38
        ):
            raise ValueError("Unexpected stock View 0xFFFFFF39 layout for header_battery")
        ff39_rec0 = bytearray(ff39_recs[0])
        struct.pack_into("<I", ff39_rec0, 12, 0x61B5)
        composer.put(
            "View",
            0x61B4,
            struct.pack("<I", 2) + bytes(ff39_rec0) + ff39_recs[1],
            require_new=True,
        )

        v2632 = composer.get("View", 0x2632)
        v2632_recs = pixo_records(v2632)
        if len(v2632) != 88 or len(v2632_recs) != 1 or word(v2632_recs[0], 12) != 0xFF39:
            raise ValueError("Unexpected stock View 0x2632 layout for header_battery")
        v2632_rec0 = bytearray(v2632_recs[0])
        struct.pack_into("<I", v2632_rec0, 12, 0x61B4)
        composer.put("View", 0x61B3, struct.pack("<I", 1) + bytes(v2632_rec0), require_new=True)

        v2630 = bytearray(composer.get("View", 0x2630))
        if (
            len(v2630) != 184
            or word(v2630, 0) != 2
            or (word(v2630, 96), word(v2630, 116), word(v2630, 124)) != (0x2632, 0x2632, 0x2632)
        ):
            raise ValueError("Unexpected stock View 0x2630 layout for header_battery")
        for at in (96, 116, 124):
            struct.pack_into("<I", v2630, at, 0x61B3)
        composer.put("View", 0x61B2, bytes(v2630), require_new=True)

        root_rows = _append_root_view_row(composer, 0x2630, 0x61B2)

        tcmd_blob = composer.get("TCmd", 0x2380)
        max_atom, head, _, _, explicit_ids, footer, funcs = tcmd_parse(tcmd_blob)
        by_atom = {a[0]: a for a in funcs}
        if by_atom[1755][:4] != (1755, 1, 0, 3):
            raise ValueError(f"Unexpected stock TCmd Atom 1755 header: {by_atom[1755][:4]}")

        branch_9row = (
            tcmd_call(1718, tcmd_int(0x2630))
            + tcmd_method(0x96, tcmd_int(0x2633), owner=0x8AA)
            + b"\x43\x05"
        )
        branch_8row = (
            tcmd_call(1718, tcmd_int(0x61B2))
            + tcmd_method(0x96, tcmd_int(0x61B5), owner=0x8AA)
            + b"\x43\x05"
        )
        new_1755 = (
            tcmd_method(0x88, tcmd_int(0x261D), owner=0x8AA)
            + tcmd_method(0x13F, tcmd_int(0x61B1), tcmd_int(0x2780), owner=0x8C6, keep=True)
            + tcmd_int(0x27A1)
            + b"\x12"
            + tcmd_op(0x07, 3 + len(branch_9row))
            + branch_9row
            + branch_8row
        )
        if len(new_1755) != 91:
            raise ValueError(f"Unexpected Atom 1755 length {len(new_1755)}")

        power_tail = (
            tcmd_method(0x7F, tcmd_sym(1755), owner=0x8A9, keep=True)
            + tcmd_op(0x07, 14)
            + tcmd_call(1720, tcmd_sym(1755))
            + b"\x42\x05"
        )
        if len(power_tail) != 29:
            raise ValueError(f"Unexpected power_tail length {len(power_tail)}")

        exp_bases = {1825: 0x21, 1826: 0x19, 1830: 0x42, 1831: 0x3B}
        rewrites: dict[int, tuple[int, int, int, int, bytes]] = {
            1755: (1755, 1, 0, 5, new_1755),
        }
        for aid, exp_base in exp_bases.items():
            atom_id, argc, local, stack, code = by_atom[aid]
            trimmed = code.rstrip(b"\x00")
            if not trimmed.endswith(b"\x42\x05") or len(trimmed) - 2 != exp_base:
                raise ValueError(
                    f"Unexpected stock TCmd Atom {aid} trim/tail (len={len(trimmed)}, tail={trimmed[-2:].hex()})"
                )
            rewrites[aid] = (atom_id, argc, local, max(stack, 4), trimmed[:-2] + power_tail)

        updated_funcs = [rewrites.get(f[0], f) for f in funcs]
        new_tcmd = tcmd_serialize(tcmd_blob, max_atom, head, explicit_ids, footer, updated_funcs)
        validate_tcmd_profile(composer.base_osos, new_tcmd, target=composer.target)
        composer.put("TCmd", 0x2380, new_tcmd)

        info.update({
            "about_dedup_views": ["0x61B2", "0x61B3", "0x61B4", "0x61B5"],
            "root_view_rows": root_rows,
            "tcmd_rewrites": [1755, 1825, 1826, 1830, 1831],
        })

    composer.change_log.append(info)
    return info


def mutate_jack_resume_resources(composer: PixoResourceComposer) -> dict:
    """Insert Str 0x61DC..0x61DE (moved from upstream's 0x61D4..0x61D6, which the lite
    Music Menu props 0x61D0..0x61D9 now occupy) and Settings Menu 0x278D 'Jack Mode' row after Sound Check."""
    for k in range(0x61DC, 0x61DF):
        for tag in composer.headers:
            if composer.has_key(tag, k):
                raise ValueError(f"jack_resume key {tag} 0x{k:04X} already allocated")
        for code in composer.locales:
            if composer.has_locale_str(code, k):
                raise ValueError(f"jack_resume locale {code!r} Str 0x{k:04X} already allocated")

    rows = pixo_records(composer.get("Menu", 0x278D))
    sc_idxs = [
        i
        for i, r in enumerate(rows)
        if len(r) == 40 and word(r, 24) == 0x283E and word(r, 32) == 0x0000FF9F
    ]
    repeat_matches = [r for r in rows if len(r) == 40 and word(r, 24) == 0x27B9]
    if len(sc_idxs) != 1 or len(repeat_matches) != 1:
        raise ValueError(
            f"Unexpected Settings Menu 0x278D layout (sound_check={sc_idxs}, repeat={len(repeat_matches)})"
        )
    template = repeat_matches[0]
    if (word(template, 4), word(template, 8), word(template, 12), word(template, 28)) != (
        0x26,
        0x1B42,
        2007 * 4 + 2,
        0x2780,
    ):
        raise ValueError("Unexpected Settings Menu 0x278D Repeat template row")

    jr_row = bytearray(template)
    for off, val in ((16, 0), (20, 0x61DC), (24, 0x61DC), (32, 0x61DC)):
        struct.pack_into("<I", jr_row, off, val)
    insert_at = sc_idxs[0] + 1
    new_rows = rows[:insert_at] + [bytes(jr_row)] + rows[insert_at:]
    composer.put("Menu", 0x278D, struct.pack("<I", len(new_rows)) + b"".join(new_rows))

    for key, text in (
        (0x61DC, b"Jack Mode\x00"),
        (0x61DD, b"Pause\x00"),
        (0x61DE, b"Resume\x00"),
    ):
        composer.put("Str ", key, text, require_new=True)

    info = {
        "feature": "jack_resume",
        "menu": "0x278D",
        "row_index": insert_at,
        "menu_rows": len(new_rows),
        "str_ids": ["0x61DC", "0x61DD", "0x61DE"],
    }
    composer.change_log.append(info)
    return info


def mutate_hw_tone_resources(composer: PixoResourceComposer) -> dict:
    """Replace Settings -> EQ (Menu 0x278D[9]) in-place with 5-row Hardware EQ submenu (0x61E0..0x61EA)."""
    for k in range(0x61E0, 0x61F0):
        for tag in composer.headers:
            if composer.has_key(tag, k):
                raise ValueError(f"hw_tone key {tag} 0x{k:04X} already allocated")
        for code in composer.locales:
            if composer.has_locale_str(code, k):
                raise ValueError(f"hw_tone locale {code!r} Str 0x{k:04X} already allocated")

    # 1. Root View 0x250D + View 0x61E1 (screen container from View 0x261A) + View 0x61E0 (list from View 0x278D)
    root_rows = _append_root_view_row(composer, 0x2790, 0x61E1)
    v261a = bytearray(composer.get("View", 0x261A))
    if (
        len(v261a) != 96
        or word(v261a, 0) != 1
        or word(v261a, 8) != 0x1800
        or struct.unpack_from("<3I", v261a, 32) != (0, 0x80000002, 1)
    ):
        raise ValueError("Unexpected stock View 0x261A layout for hw_tone")
    struct.pack_into("<II", v261a, 16, 0x61E0, 0xFFFFFFFF)
    composer.put("View", 0x61E1, bytes(v261a), require_new=True)

    v278d = composer.get("View", 0x278D)
    v278d_recs = pixo_records(v278d)
    if (
        len(v278d) != 84
        or len(v278d_recs) != 1
        or word(v278d_recs[0], 4) != 0x1780
        or word(v278d_recs[0], 12) != 0xFF1E
    ):
        raise ValueError("Unexpected stock View 0x278D layout for hw_tone")
    composer.put("View", 0x61E0, v278d, require_new=True)

    # 2. TCmd 0x2380: dynamically allocate tone_open / tone_screen after max_atom (>= 2287)
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    tone_base = max(max_atom, 2287)
    tone_open, tone_screen = tone_base, tone_base + 1
    composer.meta["hw_tone_atoms"] = (tone_open, tone_screen)

    opening = (
        tcmd_call(1751, tcmd_int(0x80), tcmd_int(0x27BE))
        + tcmd_method(0x74, tcmd_sym(tone_screen), owner=0x8A9)
        + tcmd_call(1802)
        + b"\x43\x05"
    )
    screen = (
        tcmd_call(1744)
        + tcmd_method(0x88, tcmd_int(0x261D), owner=0x8AA)
        + tcmd_call(1718, tcmd_int(0x61E1))
        + b"\x43\x05"
    )
    added = [
        (tone_open, 1, 0, 4, opening),
        (tone_screen, 1, 0, 4, screen),
    ]
    composer.put(
        "TCmd",
        0x2380,
        tcmd_serialize(
            tcmd_blob,
            tone_screen + 1,
            head,
            explicit_ids + (tone_open, tone_screen),
            footer,
            list(orig_funcs) + added,
        ),
    )

    # 3. Mutate Settings Menu 0x278D Row 'EQ' in-place (preserves exact row count) + build 5-row Menu 0x61E0
    rows = pixo_records(composer.get("Menu", 0x278D))
    eq_idxs = [
        i for i, r in enumerate(rows)
        if len(r) == 40 and word(r, 24) == 0x27BD and word(r, 32) == 0x27BE
    ]
    repeat_matches = [r for r in rows if len(r) == 40 and word(r, 24) == 0x27B9]
    if len(eq_idxs) != 1 or len(repeat_matches) != 1:
        raise ValueError(
            f"Unexpected Settings Menu 0x278D layout for hw_tone (eq={eq_idxs}, repeat={len(repeat_matches)})"
        )
    eq_idx = eq_idxs[0]
    eq_row = bytearray(rows[eq_idx])
    if (word(eq_row, 4), word(eq_row, 8), word(eq_row, 12), word(eq_row, 20), word(eq_row, 28)) != (
        0x26,
        0x1B42,
        2023 * 4 + 2,
        0x030D27BE,
        0x2780,
    ):
        raise ValueError("Unexpected Settings Menu 0x278D EQ template row")
    struct.pack_into("<I", eq_row, 12, tone_open * 4 + 2)
    struct.pack_into("<I", eq_row, 24, 0x61E0)
    new_278d = list(rows)
    new_278d[eq_idx] = bytes(eq_row)
    composer.put("Menu", 0x278D, struct.pack("<I", len(new_278d)) + b"".join(new_278d))

    template = repeat_matches[0]
    if (word(template, 4), word(template, 8), word(template, 12), word(template, 28)) != (
        0x26,
        0x1B42,
        2007 * 4 + 2,
        0x2780,
    ):
        raise ValueError("Unexpected Settings Menu 0x278D Repeat template row")

    sub_rows = []
    for key in (0x61E1, 0x61E2, 0x61E3, 0x61E4):
        row = bytearray(template)
        for off, val in ((16, 0), (20, key), (24, key), (32, key)):
            struct.pack_into("<I", row, off, val)
        sub_rows.append(bytes(row))
    rst_row = bytearray(template)
    for off, val in ((4, 0x20), (16, 0), (20, 0x61E5), (24, 0x61E5), (32, 0x61E5)):
        struct.pack_into("<I", rst_row, off, val)
    sub_rows.append(bytes(rst_row))
    composer.put("Menu", 0x61E0, struct.pack("<I", len(sub_rows)) + b"".join(sub_rows), require_new=True)

    # 4. MAIN Str resources 0x61E1..0x61EA
    entries = (
        (0x61E1, b"Bass\x00"),
        (0x61E2, b"Treble\x00"),
        (0x61E3, b"Mode\x00"),
        (0x61E4, b"Treble Freq\x00"),
        (0x61E5, b"Reset Flat (0 dB)\x00"),
        (0x61E6, b"Adaptive\x00"),
        (0x61E7, b"130 Hz\x00"),
        (0x61E8, b"200 Hz\x00"),
        (0x61E9, b"8 kHz\x00"),
        (0x61EA, b"4 kHz\x00"),
    )
    for key, blob in entries:
        composer.put("Str ", key, blob, require_new=True)

    info = {
        "feature": "hw_tone",
        "root_view_rows": root_rows,
        "views": ["0x61E0", "0x61E1"],
        "menus": ["0x278D", "0x61E0"],
        "menu_278d_row_index": eq_idx,
        "menu_278d_rows": len(new_278d),
        "menu_61e0_rows": len(sub_rows),
        "tcmd_atoms": [tone_open, tone_screen],
        "str_ids": [f"0x{key:04X}" for key, _ in entries],
    }
    composer.change_log.append(info)
    return info


def mutate_artist_chrono_resources(composer: PixoResourceComposer) -> dict:
    """Insert Str 0x61F0..0x61F2, 0x61FC ('Artist Albums'/'Title'/'Year+'/'Year-') into Settings Menu 0x278D before Backlight Timer."""
    for k in (0x61F0, 0x61F1, 0x61F2, 0x61FC):
        for tag in composer.headers:
            if composer.has_key(tag, k):
                raise ValueError(f"artist_chrono key {tag} 0x{k:04X} already allocated")
        for code in composer.locales:
            if composer.has_locale_str(code, k):
                raise ValueError(f"artist_chrono locale {code!r} Str 0x{k:04X} already allocated")

    rows = pixo_records(composer.get("Menu", 0x278D))
    bl_idxs = [
        i
        for i, r in enumerate(rows)
        if len(r) == 40 and word(r, 24) == 0x27A3 and word(r, 32) == 0x0000FFAB
    ]
    repeat_matches = [r for r in rows if len(r) == 40 and word(r, 24) == 0x27B9]
    if len(bl_idxs) != 1 or len(repeat_matches) != 1:
        raise ValueError(
            f"Unexpected Settings Menu 0x278D layout for artist_chrono (backlight={bl_idxs}, repeat={len(repeat_matches)})"
        )
    template = repeat_matches[0]
    if (word(template, 4), word(template, 8), word(template, 12), word(template, 28)) != (
        0x26,
        0x1B42,
        2007 * 4 + 2,
        0x2780,
    ):
        raise ValueError("Unexpected Settings Menu 0x278D Repeat template row")

    ac_row = bytearray(template)
    for off, val in ((16, 0), (20, 0x61F0), (24, 0x61F0), (32, 0x61F0)):
        struct.pack_into("<I", ac_row, off, val)
    insert_at = bl_idxs[0]
    new_rows = rows[:insert_at] + [bytes(ac_row)] + rows[insert_at:]
    composer.put("Menu", 0x278D, struct.pack("<I", len(new_rows)) + b"".join(new_rows))

    entries = (
        (0x61F0, b"Artist Albums\x00"),
        (0x61F1, b"Title\x00"),
        (0x61F2, b"Year+\x00"),
        (0x61FC, b"Year-\x00"),
    )
    for key, blob in entries:
        composer.put("Str ", key, blob, require_new=True)

    info = {
        "feature": "artist_chrono",
        "menu": "0x278D",
        "row_index": insert_at,
        "menu_rows": len(new_rows),
        "str_ids": [f"0x{key:04X}" for key, _ in entries],
    }
    composer.change_log.append(info)
    return info


COMPILATIONS_STR = 0x61C3  # label, Settings prop id and list title
COMPILATIONS_MAIN = 0x61C7  # Main Menu row label / id and its Settings -> Main Menu prop
COMPILATIONS_MAIN_LABEL = 0x61C8  # indented label inside Settings -> Main Menu


HOLD_MENU_PROP = 0x61C9  # Settings -> Hold Menu (prefs[0xB39] bit 1, 1 = Off)
HOLD_MENU_STOCK_CODE = bytes.fromhex("3b08b83500cb395400003a0001024305")


def _add_settings_option_row(composer: PixoResourceComposer, template_row: bytes, prop: int, label: bytes) -> int:
    """Insert an On/Off row for a compilations.c option prop before Backlight Timer."""
    for tag in ("View", "Menu", "Str "):
        if composer.has_key(tag, prop):
            raise ValueError(f"option key {tag} 0x{prop:04X} already allocated")
    composer.put("Str ", prop, label + b"\x00", require_new=True)
    rows = pixo_records(composer.get("Menu", 0x278D))
    bl_idxs = [
        i
        for i, r in enumerate(rows)
        if len(r) == 40 and word(r, 24) == 0x27A3 and word(r, 32) == 0x0000FFAB
    ]
    if len(bl_idxs) != 1:
        raise ValueError(f"Unexpected Settings Menu 0x278D layout for option 0x{prop:04X}")
    row = bytearray(template_row)
    for off, val in ((16, 0), (20, prop), (24, prop), (32, prop)):
        struct.pack_into("<I", row, off, val)
    rows = rows[: bl_idxs[0]] + [bytes(row)] + rows[bl_idxs[0] :]
    composer.put("Menu", 0x278D, struct.pack("<I", len(rows)) + b"".join(rows))
    return bl_idxs[0]


def _add_hold_menu_setting(composer: PixoResourceComposer, template_row: bytes) -> bool:
    """Gate hold_menu's atom 1972 on Settings -> Hold Menu; no-op when hold_menu is not built."""
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, funcs = tcmd_parse(tcmd_blob)
    new_funcs: list[tuple[int, int, int, int, bytes]] = []
    patched = False
    for atom, argc, local, stack, code in funcs:
        if atom == 1972 and code != HOLD_MENU_STOCK_CODE:
            body = code[:-1] if code.endswith(b"\x43\x05\x00") else code
            if not body.endswith(b"\x43\x05") or HOLD_MENU_STOCK_CODE not in body:
                raise ValueError(f"Unexpected hold_menu atom 1972 bytecode: {code.hex()}")
            code = (
                tcmd_method(0xE6, tcmd_int(-16), owner=0x8B9, keep=True)
                + tcmd_op(0x07, 3 + len(body))
                + body
                + HOLD_MENU_STOCK_CODE
            )
            code += bytes(len(code) % 2)
            stack = max(stack, 6)
            patched = True
        new_funcs.append((atom, argc, local, stack, code))
    if not patched:
        return False
    new_tcmd = tcmd_serialize(tcmd_blob, max_atom, head, explicit_ids, footer, new_funcs)
    validate_tcmd_profile(composer.base_osos, new_tcmd, target=composer.target)
    composer.put("TCmd", 0x2380, new_tcmd)
    _add_settings_option_row(composer, template_row, HOLD_MENU_PROP, b"Hold Menu")
    return True


def mutate_artists_comp_resources(composer: PixoResourceComposer) -> dict:
    """Add Settings -> Compilations (0x61C3), the script that opens the Compilations list and
    its Main Menu row. The Music menu row is added by mutate_lite_menus.
    """
    for k in (
        COMPILATIONS_STR,
        COMPILATIONS_MAIN,
        COMPILATIONS_MAIN_LABEL,
    ):
        for tag in ("View", "Menu", "Str "):
            if composer.has_key(tag, k):
                raise ValueError(f"artists_comp key {tag} 0x{k:04X} already allocated")
    composer.put("Str ", COMPILATIONS_STR, b"Compilations\x00", require_new=True)

    # 1. Settings Menu 0x278D: On/Off toggle row before Backlight Timer.
    rows = pixo_records(composer.get("Menu", 0x278D))
    bl_idxs = [
        i
        for i, r in enumerate(rows)
        if len(r) == 40 and word(r, 24) == 0x27A3 and word(r, 32) == 0x0000FFAB
    ]
    repeat_matches = [r for r in rows if len(r) == 40 and word(r, 24) == 0x27B9]
    if len(bl_idxs) != 1 or len(repeat_matches) != 1:
        raise ValueError(
            f"Unexpected Settings Menu 0x278D layout for artists_comp (backlight={bl_idxs}, repeat={len(repeat_matches)})"
        )
    template = repeat_matches[0]
    if (word(template, 4), word(template, 8), word(template, 12), word(template, 28)) != (
        0x26,
        0x1B42,
        2007 * 4 + 2,
        0x2780,
    ):
        raise ValueError("Unexpected Settings Menu 0x278D Repeat template row")
    comp_row = bytearray(template)
    for off, val in ((16, 0), (20, COMPILATIONS_STR), (24, COMPILATIONS_STR), (32, COMPILATIONS_STR)):
        struct.pack_into("<I", comp_row, off, val)
    insert_at = bl_idxs[0]
    new_rows = rows[:insert_at] + [bytes(comp_row)] + rows[insert_at:]
    composer.put("Menu", 0x278D, struct.pack("<I", len(new_rows)) + b"".join(new_rows))

    # 2. TCmd: the script that opens the Compilations album list.
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    comp_open = max(max_atom, 2287)
    show_albums = (
        tcmd_call(1751, tcmd_int(0x80), tcmd_int(COMPILATIONS_STR)) + tcmd_call(1942)
    )
    open_code = (
        tcmd_method(0xE6, tcmd_int(-5), owner=0x8B9, keep=True)
        + tcmd_op(0x07, 3 + len(show_albums))
        + show_albums
        + b"\x43\x05"
    )
    new_tcmd = tcmd_serialize(
        tcmd_blob,
        comp_open + 1,
        head,
        explicit_ids + (comp_open,),
        footer,
        list(orig_funcs) + [(comp_open, 0, 0, 6, open_code)],
    )
    validate_tcmd_profile(composer.base_osos, new_tcmd, target=composer.target)
    composer.put("TCmd", 0x2380, new_tcmd)
    composer.meta["comp_open"] = comp_open

    # 5. Main Menu: a Compilations row after Albums, shown like every stock Main Menu item when
    #    its Settings -> Main Menu entry (prop COMPILATIONS_MAIN) reads On.
    composer.put("Str ", COMPILATIONS_MAIN, b"Compilations\x00", require_new=True)
    composer.put("Str ", COMPILATIONS_MAIN_LABEL, b"\xc2\xa0Compilations\x00", require_new=True)
    main_rows = pixo_records(composer.get("Menu", 0x2512))
    main_album = [i for i, r in enumerate(main_rows) if len(r) == 40 and word(r, 32) == 0x25F5]
    if len(main_rows) != 21 or main_album != [3]:
        raise ValueError(f"Unexpected stock Main Menu 0x2512 layout (albums={main_album})")
    tmpl = main_rows[3]
    if (word(tmpl, 4), word(tmpl, 8), word(tmpl, 12), word(tmpl, 24), word(tmpl, 28)) != (
        0x26,
        0x1B3E,
        1941 * 4 + 2,
        0x25AE,
        8,
    ):
        raise ValueError("Unexpected stock Main Menu Albums row")
    main_row = bytearray(tmpl)
    for off, val in ((4, 0x22), (12, comp_open * 4 + 2), (20, COMPILATIONS_MAIN), (32, COMPILATIONS_MAIN)):
        struct.pack_into("<I", main_row, off, val)
    main_rows = main_rows[:4] + [bytes(main_row)] + main_rows[4:]
    composer.put("Menu", 0x2512, struct.pack("<I", len(main_rows)) + b"".join(main_rows))

    mm_rows = pixo_records(composer.get("Menu", 0x278F))
    mm_album = [i for i, r in enumerate(mm_rows) if len(r) == 40 and word(r, 24) == 0x25F5]
    if len(mm_rows) != 19 or mm_album != [3]:
        raise ValueError(f"Unexpected stock Settings Main Menu 0x278F layout (albums={mm_album})")
    tmpl = mm_rows[3]
    if (word(tmpl, 4), word(tmpl, 8), word(tmpl, 12), word(tmpl, 28), word(tmpl, 32)) != (
        0x26,
        0x1B42,
        2007 * 4 + 2,
        0x2780,
        0xFF92,
    ):
        raise ValueError("Unexpected stock Settings Main Menu Albums row")
    mm_row = bytearray(tmpl)
    for off, val in (
        (4, 0x22),
        (20, COMPILATIONS_MAIN_LABEL),
        (24, COMPILATIONS_MAIN),
        (32, COMPILATIONS_MAIN_LABEL),
    ):
        struct.pack_into("<I", mm_row, off, val)
    mm_rows = mm_rows[:4] + [bytes(mm_row)] + mm_rows[4:]
    composer.put("Menu", 0x278F, struct.pack("<I", len(mm_rows)) + b"".join(mm_rows))

    # 6. Settings -> Hold Menu (On: Hold-MENU jumps to the Main Menu and toggles the backlight
    #    there; Off: stock, Hold-MENU toggles the backlight everywhere).
    hold_menu_setting = _add_hold_menu_setting(composer, bytes(comp_row))

    info = {
        "feature": "artists_comp",
        "hold_menu_setting": hold_menu_setting,
        "main_menu_rows": len(main_rows),
        "settings_main_menu_rows": len(mm_rows),
        "settings_row_index": insert_at,
        "settings_rows": len(new_rows),
        "tcmd_atom": comp_open,
        "str_id": f"0x{COMPILATIONS_STR:04X}",
    }
    composer.change_log.append(info)
    return info


# --- Editable Main Menu / Music Menu -------------------------------------------------------
# Stock hides a Main Menu row with the script call UI2.159(menu id, row key, 3, visible): atom
# 1728(key, menu, visible) wraps it, the key being the low 16 bits (signed) of the row's label
# word. Atom 1731 re-applies it for every stock Main Menu item whenever the Main Menu is
# shown; atom 1924 presents the Music menu. Both are extended here to do the same for our
# rows, asking compilations_script (Query selector 0xE6, op -32 - item) what is shown.
PQ_MAIN = 0x61CB  # Main Menu Playing Queue row label / id and its Settings -> Main Menu prop
PQ_MAIN_LABEL = 0x61CC  # indented label inside the settings lists
MUSIC_MENU_STR = 0x61CD  # Settings row "Music Menu"
MUSIC_MENU_LIST = 0x61CE  # its Menu + row-template View
MUSIC_MENU_VIEW = 0x61CF  # its screen container
MUSIC_MENU_SCROLL = 0x61DB  # its scrolling list view
MUSIC_MENU_PROP0 = 0x61D0  # .. 0x61DA: one On/Off prop per Music menu item
# (select atom of the stock Music row, Main Menu prop whose Settings -> Main Menu label is reused)
MUSIC_MENU_STOCK = (
    (1906, 0x2605),  # Playlists
    (1958, 0x25F1),  # Artists
    (1943, 0x25F5),  # Albums
    None,            # Compilations (ours)
    (1925, 0x25F2),  # Songs
    (1949, 0x260C),  # Podcasts
    (1965, 0x25F6),  # Genres
    (1936, 0x25F7),  # Composers
    (1918, 0x2606),  # Audiobooks
    None,            # Playing Queue (ours)
    None,            # Search (the search feature adds the row itself)
)
MUSIC_ITEM_SEARCH = 10
SEARCH_STR = 0x6124  # Search row label, Main Menu row id
SEARCH_MAIN_PROP = 0x612B  # Settings -> Main Menu -> Search


# Main Menu rows top to bottom, by row id (user's order, 2026-12-10).
MAIN_MENU_ORDER = (
    0x61CB,  # Queue
    0x25F3,  # Music
    0x2605,  # Playlists
    0x25F1,  # Artists
    0x25F5,  # Albums
    0x25F2,  # Songs
    0x61C7,  # Compilations
    0x25F6,  # Genres
    0x25F7,  # Composers
    0x260C,  # Podcasts
    0x2606,  # Audiobooks
    0x6124,  # Search
    0x2604,  # Extras
    0x25F8,  # Clock
    0x25FC,  # Contacts
    0x25FD,  # Calendar
    0x25FE,  # Calendars
    0x2600,  # Notes
    0x25FB,  # Games
    0x2602,  # Backlight
    0x2603,  # Sleep
    0x260B,  # Shuffle Songs
    0x25F0,  # Now Playing
    0xFFBF,  # Settings
)
# Music menu rows top to bottom, by item number: Queue, Playlists, Artists, Albums, Songs,
# Compilations, Genres, Composers, Podcasts, Audiobooks (the Main Menu order, 2026-12-10), Search.
MUSIC_MENU_ORDER = (9, 0, 1, 2, 4, 3, 6, 7, 5, 8, 10)
OTG_PROP = 0x61CA  # Settings -> On-The-Go (prefs[0xB39] bit 2, 1 = Off)
OTG_ADD_STR = 0x6197  # "Add to On-The-Go" row label
SAVE_OTG_STR = 0x61FD  # Queue Options -> "Save to On-The-Go"
# (sheet container view, its menu): song, album, music-song and artist Options sheets
# (screen view, menu, script op answering "show the row?"): -17 = setting On; the Now Playing
# sheet uses -19 = setting On and the playing song can be added (not playing On-The-Go itself).
OTG_SHEETS = (
    (0x6190, 0x6192, -17, OTG_ADD_STR), (0x61A0, 0x61A2, -17, OTG_ADD_STR),
    (0x61A6, 0x61A8, -17, OTG_ADD_STR), (0x619E, 0x619D, -17, OTG_ADD_STR),
    (0x6100, 0x6102, -19, OTG_ADD_STR),
    (0x61F8, 0x61F9, -17, SAVE_OTG_STR), (0x61FA, 0x61FB, -17, SAVE_OTG_STR),
)


def mutate_search_resources(composer: PixoResourceComposer) -> dict:
    """Compose Phase 35B Music -> Search (0x6123..0x612B & Main Menu child Str 0x6116) resources."""
    view_id, bmp_id, pin_prop, child_str_id = 0x6123, 0x6129, 0x612B, 0x6116

    for k in (*range(0x6123, 0x612C), child_str_id):
        for tag in composer.headers:
            if composer.has_key(tag, k):
                raise ValueError(f"search key {tag} 0x{k:04X} already allocated")
        for code in composer.locales:
            if composer.has_locale_str(code, k):
                raise ValueError(f"search locale {code!r} Str 0x{k:04X} already allocated")

    # 1. Root View 0x250D row & unified 138x91 View 0x6123 -> BitmapView 0x6129 (cls 0x1280)
    root_rows = _append_root_view_row(composer, 0x2790, view_id)
    v4583_recs = pixo_records(composer.get("View", 0x4583))
    if not v4583_recs or word(v4583_recs[0], 4) != 0x1280:
        raise ValueError("Unexpected stock View 0x4583[0] bitmap template for search")
    bmp_rec = bytearray(v4583_recs[0])
    struct.pack_into("<II", bmp_rec, 12, bmp_id, 0x2500)
    for at, triple in (
        (28, (0, 0x80000002, 0)),
        (40, (0, 0x80000002, 0)),
        (52, (0, 0x80000008, 91)),
        (64, (0, 0x80000004, 138)),
    ):
        struct.pack_into("<3I", bmp_rec, at, *triple)
    composer.put("View", view_id, struct.pack("<I", 1) + bytes(bmp_rec), require_new=True)

    # 2. TCmd 0x2380: 12 Search atoms (0..11) & Atom 1731 Main Menu visibility extension
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    srch_base = max(max_atom, 2287)
    (
        srch_open,
        srch_screen,
        srch_leave,
        srch_select,
        srch_hold_select,
        srch_next,
        srch_prev,
        srch_hold_next,
        srch_hold_prev,
        srch_menu,
        srch_wheel,
        srch_noop,
    ) = range(srch_base, srch_base + 12)
    composer.meta["srch_open_atom"] = srch_open
    composer.meta["srch_atoms"] = tuple(range(srch_base, srch_base + 12))

    finish = b"\x43\x05"
    vm_call = lambda prop, keep=False: tcmd_method(
        0x13F, tcmd_int(prop), tcmd_int(0x2780), owner=0x8C6, keep=keep
    )
    if_local0_eq = lambda val, body: (
        tcmd_op(0x56, 0) + tcmd_int(val) + b"\x12" + tcmd_op(0x07, 3 + len(body)) + body
    )
    if_vm_then = lambda prop, body: (
        vm_call(prop, keep=True) + tcmd_int(1) + b"\x12" + tcmd_op(0x07, 3 + len(body)) + body + finish
    )

    opening = (
        vm_call(0x612A)
        + tcmd_call(1751, tcmd_int(0x80), tcmd_int(0x6124))
        + tcmd_method(0x74, tcmd_sym(srch_screen), owner=0x8A9)
        + tcmd_call(1802)
        + finish
    )
    binds = (
        (3, 0x6F, srch_select),
        (2, 0x6F, srch_hold_select),
        (3, 0x5A, srch_next),
        (0, 0x57, srch_noop),
        (2, 0x5A, srch_hold_next),
        (3, 0x59, srch_prev),
        (0, 0x58, srch_noop),
        (2, 0x59, srch_hold_prev),
        (3, 0x6E, srch_menu),
        (2, 0x6E, 1972),
    )
    screen = (
        tcmd_call(1842)
        + tcmd_call(1744)
        + tcmd_method(0x88, tcmd_int(0x261D), owner=0x8AA)
        + tcmd_call(1751, tcmd_int(0x80), tcmd_int(0x6124))
        + vm_call(0x6129)
        + tcmd_call(1718, tcmd_int(view_id))
        + tcmd_call(1802)
        + tcmd_call(1739, tcmd_sym(srch_select))
        + tcmd_call(1737, tcmd_sym(srch_menu))
        + b"".join(
            tcmd_method(0x68, tcmd_int(t), tcmd_int(k), tcmd_sym(a), owner=0x8A9)
            for t, k, a in binds
        )
        + tcmd_call(1741, tcmd_sym(srch_wheel))
        + tcmd_method(0x77, tcmd_sym(srch_leave), owner=0x8A9)
        + tcmd_method(0x78, tcmd_sym(srch_leave), owner=0x8A9)
        + finish
    )
    rearm_1843 = tcmd_call(1843)
    leave_code = (
        vm_call(0x6126)
        + b"".join(
            tcmd_method(0x69, tcmd_int(t), tcmd_int(k), owner=0x8A9)
            for t, k in ((2, 0x6F), (0, 0x57), (0, 0x58))
        )
        + tcmd_method(0x6D, tcmd_int(9), owner=0x8A9)
        + tcmd_call(1775)
        + tcmd_call(1802)
        + tcmd_method(0x68, tcmd_int(2), tcmd_int(0x6E), tcmd_sym(1972), owner=0x8A9)
        + tcmd_call(1779)
        + tcmd_call(1744)
        + tcmd_method(0x10A, owner=0x8B9, keep=True)
        + tcmd_op(0x07, 3 + len(rearm_1843))
        + rearm_1843
        + finish
    )
    release_noop = tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)
    act_artist_core = tcmd_call(1751, tcmd_int(0x3300), tcmd_int(0x331C)) + tcmd_call(1942)
    act_songs_core = tcmd_call(1751, tcmd_int(0x3300), tcmd_int(0x331D)) + tcmd_call(1926)
    act_artist_songs_core = tcmd_call(1751, tcmd_int(0x3300), tcmd_int(0x331C)) + tcmd_call(1926)
    act_np_core = (
        tcmd_call(1751, tcmd_int(0x3300), tcmd_int(0x332B))
        + tcmd_method(0x75, tcmd_sym(1867), b"\x3f", owner=0x8A9)
        + tcmd_call(1737, tcmd_sym(1712))
        + tcmd_call(1739, tcmd_sym(1881))
        + tcmd_call(1775)
        + tcmd_method(0x68, b"\x3e", tcmd_int(0x57), tcmd_sym(1877), owner=0x8A9)
        + tcmd_method(0x68, b"\x3e", tcmd_int(0x58), tcmd_sym(1877), owner=0x8A9)
        + tcmd_call(1741, tcmd_sym(1865))
        + tcmd_method(0x78, tcmd_sym(1871), owner=0x8A9)
        + tcmd_method(0x77, tcmd_sym(1872), owner=0x8A9)
    )

    act_artist = act_artist_core + finish
    act_songs = act_songs_core + finish
    act_artist_songs = act_artist_songs_core + finish
    act_np = act_np_core + finish
    select_code = (
        vm_call(0x612D, keep=True)
        + tcmd_op(0x57, 0)
        + b"\x51"
        + if_local0_eq(1, act_artist)
        + if_local0_eq(2, act_songs)
        + if_local0_eq(3, act_np)
        + if_local0_eq(5, act_artist_songs)
        + finish
    )
    act_artist_hold = act_artist_core + release_noop + finish
    act_artist_songs_hold = act_artist_songs_core + release_noop + finish
    pn_atoms = composer.meta.get("play_next_atoms")
    if pn_atoms is not None:
        pn_screen = pn_atoms[0]
        act_pn = (
            tcmd_call(1751, tcmd_int(0x80), tcmd_int(0x6190))
            + tcmd_method(0x74, tcmd_sym(pn_screen), owner=0x8A9)
            + tcmd_call(1802)
            + release_noop
            + finish
        )
    else:
        act_pn = b""
    act_songs_hold = act_songs_core + release_noop + finish
    act_np_hold = act_np_core + release_noop + finish
    hold_select_code = (
        vm_call(0x6127, keep=True)
        + tcmd_op(0x57, 0)
        + b"\x51"
        + if_local0_eq(1, act_artist_hold)
        + if_local0_eq(5, act_artist_songs_hold)
        + (if_local0_eq(4, act_pn) if act_pn else (if_local0_eq(2, act_songs_hold) + if_local0_eq(3, act_np_hold)))
        + finish
    )
    next_code = if_vm_then(0x612E, tcmd_call(1783) + finish)
    prev_code = if_vm_then(0x612F, tcmd_call(1784) + finish)
    hold_next_code = if_vm_then(0x6128, tcmd_call(1783) + finish)
    hold_prev_code = if_vm_then(0x6128, tcmd_call(1784) + finish)
    menu_code = if_vm_then(0x612C, tcmd_call(1712, b"\x42") + finish)

    extra_1731 = tcmd_call(1730, tcmd_int(0x6124))
    guard_1708_srch = (
        tcmd_method(0x7F, tcmd_sym(srch_screen), owner=0x8A9, keep=True)
        + tcmd_op(0x07, 5)
        + b"\x42\x05"
    )
    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    patched_1708 = False
    patched_1731 = False
    atom_1731_len = 0
    for atom, argc, local, stack, code in orig_funcs:
        if atom == 1708:
            if not code.endswith(finish) and code.endswith(finish + b"\x00"):
                code = code[:-1]
            if not code.endswith(finish):
                raise ValueError(f"Unexpected TCmd atom 1708 bytecode tail for search: {code.hex()}")
            code = guard_1708_srch + code
            stack = max(stack, 3)
            patched_1708 = True
        elif atom == 1731:
            anchor = None
            for cand_id in (0x6151, 0x6133, 0x25FB):
                cand = tcmd_call(1730, tcmd_int(cand_id))
                if cand in code:
                    anchor = cand
                    break
            if not code.endswith(finish) and code.endswith(finish + b"\x00"):
                code = code[:-1]
            if anchor is None or len(code) < 22 or code.count(anchor) != 1 or code[14] != 7 or code[-2:] != finish:
                raise ValueError(f"Unexpected TCmd atom 1731 layout for search ({len(code)}B)")
            disp = struct.unpack_from(">H", code, 15)[0]
            patched = bytearray(code.replace(anchor, anchor + extra_1731, 1))
            struct.pack_into(">H", patched, 15, disp + len(extra_1731))
            code = bytes(patched)
            stack = max(stack, 3)
            atom_1731_len = len(code) + (len(code) % 2)
            patched_1731 = True
        updated_funcs.append((atom, argc, local, stack, code))
    if not (patched_1708 and patched_1731):
        raise ValueError(f"Missing stock TCmd atoms for search (1708={patched_1708}, 1731={patched_1731})")
    updated_funcs = _prepend_atom_1776_guard(
        updated_funcs,
        srch_screen,
        ((3, 0x5A, srch_next), (3, 0x59, srch_prev), (2, 0x5A, srch_hold_next), (2, 0x59, srch_hold_prev)),
    )

    added = [
        (srch_open, 1, 0, 5, opening),
        (srch_screen, 1, 0, 6, screen),
        (srch_leave, 1, 0, 5, leave_code),
        (srch_select, 1, 1, 6, select_code),
        (srch_hold_select, 1, 1, 6, hold_select_code),
        (srch_next, 1, 0, 5, next_code),
        (srch_prev, 1, 0, 5, prev_code),
        (srch_hold_next, 1, 0, 5, hold_next_code),
        (srch_hold_prev, 1, 0, 5, hold_prev_code),
        (srch_menu, 1, 0, 5, menu_code),
        (srch_wheel, 1, 0, 2, finish),
        (srch_noop, 1, 0, 2, finish),
    ]
    new_explicit = explicit_ids + tuple(a for a, *_ in added)
    new_tcmd = tcmd_serialize(
        tcmd_blob,
        srch_base + 12,
        head,
        new_explicit,
        footer,
        updated_funcs + added,
    )
    validate_tcmd_profile(composer.base_osos, new_tcmd, target=composer.target)
    composer.put("TCmd", 0x2380, new_tcmd)

    # 3. Menus: Music (0x25EE), Main Menu (0x2512) & Settings -> Main Menu (0x278F)
    music_rows = pixo_records(composer.get("Menu", 0x25EE))
    ab_idx = [i for i, r in enumerate(music_rows) if len(r) == 40 and word(r, 12) == 1918 * 4 + 2]
    if len(ab_idx) != 1:
        raise ValueError(f"Expected 1 Audiobooks row in Menu 0x25EE, found {ab_idx}")
    ins_25ee = ab_idx[0] + 1
    search_music_row = _make_action_row(music_rows[ab_idx[0]], srch_open, 0x6124)
    new_25ee = music_rows[:ins_25ee] + [search_music_row] + music_rows[ins_25ee:]
    composer.put("Menu", 0x25EE, struct.pack("<I", len(new_25ee)) + b"".join(new_25ee))

    menu_counts: dict[str, int] = {"0x25EE": len(new_25ee)}
    menu_indices: dict[str, int] = {"0x25EE": ins_25ee}
    for menu_key, field in ((0x2512, 20), (0x278F, 24)):
        orig_rows = pixo_records(composer.get("Menu", menu_key))
        matches = [
            i for i, r in enumerate(orig_rows) if len(r) == 40 and (word(r, field) & 0xFFFF) == 0x2606
        ]
        if len(matches) != 1:
            raise ValueError(
                f"Expected 1 Audiobooks anchor (0x2606) in Menu 0x{menu_key:04X}, found {matches}"
            )
        at = matches[0]
        row = bytearray(orig_rows[at])
        if menu_key == 0x2512:
            for off, val in ((4, 0x22), (12, srch_open * 4 + 2), (20, 0x6124), (32, 0x6124)):
                struct.pack_into("<I", row, off, val)
        else:
            for off, val in ((4, 0x22), (20, child_str_id), (24, pin_prop), (32, child_str_id)):
                struct.pack_into("<I", row, off, val)
        ins_at = at + 1
        new_rows = orig_rows[:ins_at] + [bytes(row)] + orig_rows[ins_at:]
        composer.put("Menu", menu_key, struct.pack("<I", len(new_rows)) + b"".join(new_rows))
        menu_counts[f"0x{menu_key:04X}"] = len(new_rows)
        menu_indices[f"0x{menu_key:04X}"] = ins_at

    # 4. MAIN Str resources 0x6124..0x6128 + Settings -> Main Menu child Str 0x6116
    str_entries = (
        (child_str_id, "\u00a0Search".encode("utf-8") + b"\x00"),
        (0x6124, b"Search\x00"),
        (0x6125, b"Matches\x00"),
        (0x6126, b"No Matches\x00"),
        (0x6127, b"clr\x00"),
        (0x6128, b"Done\x00"),
    )
    for key, blob in str_entries:
        composer.put("Str ", key, blob, require_new=True)

    info = {
        "feature": "search",
        "view_250d_rows": root_rows,
        "views": [f"0x{view_id:04X}"],
        "bmp_view_id": f"0x{bmp_id:04X}",
        "menus": menu_counts,
        "menu_indices": menu_indices,
        "tcmd_atoms": list(range(srch_base, srch_base + 12)),
        "tcmd_1731_len": atom_1731_len,
        "str_ids": [f"0x{key:04X}" for key, _ in str_entries],
    }
    composer.change_log.append(info)
    return info


def _row_key(row: bytes) -> int:
    """The signed 16-bit key UI2.159 selector 3 compares: low half of the row's label word."""
    return struct.unpack_from("<h", row, 20)[0]


def mutate_lite_menus(composer: PixoResourceComposer) -> dict:
    """Settings -> Music Menu, plus Compilations / Playing Queue rows in the Music and Main menus."""
    comp_open = composer.meta["comp_open"]
    for k in range(PQ_MAIN, MUSIC_MENU_PROP0 + len(MUSIC_MENU_STOCK)):
        for tag in ("View", "Menu", "Str "):
            if composer.has_key(tag, k):
                raise ValueError(f"lite_menus key {tag} 0x{k:04X} already allocated")
    have_queue = "up_next_atoms" in composer.meta
    visible = lambda item: tcmd_method(0xE6, tcmd_int(-32 - item), owner=0x8B9, keep=True)  # noqa: E731
    apply = lambda key, menu, item: tcmd_call(1728, tcmd_int(key), tcmd_int(menu), visible(item))  # noqa: E731
    finish = b"\x43\x05"

    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, funcs = tcmd_parse(tcmd_blob)
    base = max(max_atom, 2287)
    pq_open, mm_open, mm_screen, np_otg_add = base, base + 1, base + 2, base + 3
    new_atoms = [mm_open, mm_screen]
    np_rows = pixo_records(composer.get("Menu", 0x6102)) if composer.has_key("Menu", 0x6102) else []
    have_np_otg = bool(np_rows) and composer.has_key("Str ", OTG_ADD_STR)
    added = [
        (
            mm_open, 1, 0, 4,
            tcmd_call(1751, tcmd_int(0x80), tcmd_int(MUSIC_MENU_STR))
            + tcmd_method(0x74, tcmd_sym(mm_screen), owner=0x8A9)
            + tcmd_call(1802)
            + finish,
        ),
        (
            mm_screen, 1, 0, 4,
            tcmd_call(1744)
            + tcmd_method(0x88, tcmd_int(0x261D), owner=0x8AA)
            + tcmd_call(1718, tcmd_int(MUSIC_MENU_VIEW))
            + finish,
        ),
    ]
    if have_np_otg:
        # Now Playing sheet -> Add to On-The-Go: add the playing song, close the sheet on success.
        close_sheet = tcmd_call(1712, b"\x42")
        added.append((
            np_otg_add, 1, 0, 6,
            tcmd_method(0xE6, tcmd_int(-18), owner=0x8B9, keep=True)
            + tcmd_op(0x07, 3 + len(close_sheet))
            + close_sheet
            + finish,
        ))
        new_atoms.append(np_otg_add)
        np_rows.append(_make_action_row(np_rows[0], np_otg_add, OTG_ADD_STR))
        composer.put("Menu", 0x6102, struct.pack("<I", len(np_rows)) + b"".join(np_rows))
    if have_queue:
        # Playing Queue from a menu row: up_next's un_open without popping an action sheet;
        # with nothing playing the preflight fails and the row does nothing.
        un_screen = composer.meta["up_next_atoms"][1]
        un_leave = composer.meta["up_next_atoms"][-1]
        show_queue = (
            tcmd_call(1751, tcmd_int(0x80), tcmd_int(0x61F3))
            + tcmd_method(0x74, tcmd_sym(un_screen), owner=0x8A9)
            + tcmd_method(0x78, tcmd_sym(un_leave), owner=0x8A9)
        )
        added.insert(0, (
            pq_open, 1, 0, 6,
            tcmd_method(0xEE, tcmd_int(-9), owner=0x8B9, keep=True)
            + tcmd_op(0x07, 3 + len(show_queue))
            + show_queue
            + finish,
        ))
        new_atoms.insert(0, pq_open)

    # 1. Music menu: Compilations after Albums, Playing Queue last.
    music_rows = pixo_records(composer.get("Menu", 0x25EE))
    search_rows = [r for r in music_rows if _row_key(r) == SEARCH_STR]
    music_rows = [r for r in music_rows if _row_key(r) != SEARCH_STR]
    if len(search_rows) != (1 if "srch_atoms" in composer.meta else 0):
        raise ValueError("Unexpected Search rows in Music Menu 0x25EE")
    if len(music_rows) != 8 or [(word(r, 12) - 2) // 4 for r in music_rows] != [
        e[0] for e in MUSIC_MENU_STOCK if e
    ]:
        raise ValueError("Unexpected stock Music Menu 0x25EE layout")
    stock_iter = iter(music_rows)
    music_new: list[bytes] = []
    music_keys: list[tuple[int, int]] = []  # (item index, row key)
    for item, entry in enumerate(MUSIC_MENU_STOCK):
        if entry is not None:
            row = next(stock_iter)
        elif item == 3:
            row = _make_action_row(music_rows[2], comp_open, COMPILATIONS_STR)
        elif item == MUSIC_ITEM_SEARCH:
            if not search_rows:
                continue
            row = search_rows[0]
        elif have_queue:
            row = _make_action_row(music_rows[2], pq_open, 0x61F3)
        else:
            continue
        music_new.append(row)
        music_keys.append((item, _row_key(row)))
    if len({k for _, k in music_keys}) != len(music_keys):
        raise ValueError("Music menu row keys are not unique")
    composer.put("Menu", 0x25EE, struct.pack("<I", len(music_new)) + b"".join(music_new))

    # 2. Main Menu: Playing Queue row before Now Playing + its Settings -> Main Menu toggle.
    main_extra = [(16, COMPILATIONS_MAIN)]
    mm_rows = pixo_records(composer.get("Menu", 0x278F))
    if have_queue:
        composer.put("Str ", PQ_MAIN, b"Queue\x00", require_new=True)
        composer.put("Str ", PQ_MAIN_LABEL, b"\xc2\xa0Queue\x00", require_new=True)
        main_rows = pixo_records(composer.get("Menu", 0x2512))
        comp_idx = [i for i, r in enumerate(main_rows) if word(r, 32) == COMPILATIONS_MAIN]
        if len(comp_idx) != 1 or word(main_rows[-1], 32) != 0x25F0:
            raise ValueError("Unexpected Main Menu 0x2512 layout for lite_menus")
        pq_row = bytearray(main_rows[comp_idx[0]])
        for off, val in ((12, pq_open * 4 + 2), (20, PQ_MAIN), (32, PQ_MAIN)):
            struct.pack_into("<I", pq_row, off, val)
        main_rows.insert(len(main_rows) - 1, bytes(pq_row))
        composer.put("Menu", 0x2512, struct.pack("<I", len(main_rows)) + b"".join(main_rows))
        comp_idx = [i for i, r in enumerate(mm_rows) if word(r, 24) == COMPILATIONS_MAIN]
        if len(comp_idx) != 1 or word(mm_rows[-1], 12) != 2051 * 4 + 2:
            raise ValueError("Unexpected Settings Main Menu 0x278F layout for lite_menus")
        pq_toggle = bytearray(mm_rows[comp_idx[0]])
        for off, val in ((20, PQ_MAIN_LABEL), (24, PQ_MAIN), (32, PQ_MAIN_LABEL)):
            struct.pack_into("<I", pq_toggle, off, val)
        mm_rows.insert(len(mm_rows) - 1, bytes(pq_toggle))
        composer.put("Menu", 0x278F, struct.pack("<I", len(mm_rows)) + b"".join(mm_rows))
        main_extra.append((17, PQ_MAIN))

    # 3. Settings -> Music Menu: one On/Off row per Music menu item.
    by_prop = {word(r, 24): r for r in mm_rows}
    toggles = []
    for item, _ in music_keys:
        entry = MUSIC_MENU_STOCK[item]
        ours = {3: COMPILATIONS_MAIN, 9: PQ_MAIN, MUSIC_ITEM_SEARCH: SEARCH_MAIN_PROP}
        src = by_prop[entry[1] if entry else ours[item]]
        row = bytearray(src)
        struct.pack_into("<I", row, 24, MUSIC_MENU_PROP0 + item)
        struct.pack_into("<I", row, 32, MUSIC_MENU_PROP0 + item)
        toggles.append(bytes(row))
    composer.put("Menu", MUSIC_MENU_LIST, struct.pack("<I", len(toggles)) + b"".join(toggles), require_new=True)
    _append_root_view_row(composer, 0x2790, MUSIC_MENU_VIEW)
    # Eleven rows: this must be the scrolling list screen (stock Settings -> Main Menu pair),
    # not the fixed sheet container 0x261A, which shows five rows and cannot scroll.
    _add_menu_screen_views(composer, MUSIC_MENU_VIEW, MUSIC_MENU_SCROLL, MUSIC_MENU_LIST)
    composer.put("View", MUSIC_MENU_LIST, composer.get("View", 0x278D), require_new=True)
    composer.put("Str ", MUSIC_MENU_STR, b"Music Menu\x00", require_new=True)
    sett = pixo_records(composer.get("Menu", 0x278D))
    mm_idx = [i for i, r in enumerate(sett) if word(r, 12) == 1756 * 4 + 2]
    if len(mm_idx) != 1 or word(sett[mm_idx[0]], 24) != 0x278F:
        raise ValueError("Unexpected Settings Menu 0x278D Main Menu row")
    music_menu_row = bytearray(sett[mm_idx[0]])
    for off, val in ((4, 0x22), (12, mm_open * 4 + 2), (20, MUSIC_MENU_STR), (32, MUSIC_MENU_STR)):
        struct.pack_into("<I", music_menu_row, off, val)
    sett.insert(mm_idx[0] + 1, bytes(music_menu_row))
    composer.put("Menu", 0x278D, struct.pack("<I", len(sett)) + b"".join(sett))

    # 4. Scripts: apply visibility when the Music menu / Main Menu is presented.
    show_music = tcmd_call(1718, tcmd_int(0x25EA))
    music_apply = b"".join(apply(key, 0x25EE, item) for item, key in music_keys)
    main_apply = b"".join(apply(key, 0x2512, item) for item, key in main_extra)
    new_funcs: list[tuple[int, int, int, int, bytes]] = []
    patched: set[int] = set()
    for atom, argc, local, stack, code in funcs:
        if atom == 1924:
            if (argc, local) != (0, 0) or not code.endswith(show_music + finish + b"\x00"):
                raise ValueError("Unexpected stock Music screen TCmd atom 1924")
            code = code[: -len(finish) - 1] + music_apply + finish
            code += bytes(len(code) % 2)
            stack = max(stack, 8)
            patched.add(atom)
        elif atom == 1731:
            guard = tcmd_method(0x76, owner=0x8A9, keep=True) + tcmd_sym(1734) + b"\x12"
            if code.endswith(finish + b"\x00"):  # alignment pad left by the search edit
                code = code[:-1]
            if (argc, local) != (0, 0) or not code.startswith(guard + b"\x07") or not code.endswith(finish):
                raise ValueError("Unexpected stock Main Menu visibility TCmd atom 1731")
            skip = struct.unpack_from(">H", code, len(guard) + 1)[0]
            if len(guard) + skip != len(code) - len(finish):
                raise ValueError("Unexpected atom 1731 branch layout")
            code = (
                guard
                + tcmd_op(0x07, skip + len(main_apply))
                + code[len(guard) + 3 : -len(finish)]
                + main_apply
                + finish
            )
            code += bytes(len(code) % 2)
            stack = max(stack, 8)
            patched.add(atom)
        new_funcs.append((atom, argc, local, stack, code))
    if patched != {1924, 1731}:
        raise ValueError(f"lite_menus could not patch atoms 1924/1731: {sorted(patched)}")

    # 5. Settings -> On-The-Go: Off hides the "Add to On-The-Go" row of every Options sheet.
    #    Each sheet screen script ends by presenting its view; hide/show the row right after.
    otg_sheets = []
    for view_id, menu_id, show_op, row_str in OTG_SHEETS:
        if not composer.has_key("Menu", menu_id):
            continue
        if [_row_key(r) for r in pixo_records(composer.get("Menu", menu_id))].count(row_str) != 1:
            raise ValueError(f"Menu 0x{menu_id:04X} does not have exactly one On-The-Go row")
        tail = tcmd_call(1718, tcmd_int(view_id)) + finish
        hits = [i for i, f in enumerate(new_funcs) if f[4].rstrip(b"\x00").endswith(tail)]
        if len(hits) != 1:
            raise ValueError(f"Expected one screen script presenting View 0x{view_id:04X}, found {len(hits)}")
        atom, argc, local, stack, code = new_funcs[hits[0]]
        code = (
            code.rstrip(b"\x00")[: -len(finish)]
            + tcmd_call(
                1728,
                tcmd_int(row_str),
                tcmd_int(menu_id),
                tcmd_method(0xE6, tcmd_int(show_op), owner=0x8B9, keep=True),
            )
            + finish
        )
        new_funcs[hits[0]] = (atom, argc, local, max(stack, 8), code + bytes(len(code) % 2))
        otg_sheets.append(f"0x{menu_id:04X}")
    if otg_sheets:
        rep_rows = [r for r in pixo_records(composer.get("Menu", 0x278D)) if word(r, 24) == 0x27B9]
        _add_settings_option_row(composer, rep_rows[0], OTG_PROP, b"On-The-Go")
    new_tcmd = tcmd_serialize(
        tcmd_blob, max(new_atoms) + 1, head, explicit_ids + tuple(new_atoms), footer, new_funcs + added
    )
    validate_tcmd_profile(composer.base_osos, new_tcmd, target=composer.target)
    composer.put("TCmd", 0x2380, new_tcmd)

    # 6. Main Menu order chosen by the user (rows are hidden by key, so order is free).
    #    Settings -> Main Menu lists its toggles in the same order, Reset Main Menu last.
    rank = {key: i for i, key in enumerate(MAIN_MENU_ORDER)}
    rank[SEARCH_MAIN_PROP] = rank[SEARCH_STR]  # its settings toggle has a prop of its own
    main_now = pixo_records(composer.get("Menu", 0x2512))
    if any(word(r, 32) & 0xFFFF not in rank for r in main_now):
        raise ValueError("Main Menu 0x2512 has a row MAIN_MENU_ORDER does not place")
    main_sorted = sorted(main_now, key=lambda r: rank[word(r, 32) & 0xFFFF])
    composer.put("Menu", 0x2512, struct.pack("<I", len(main_sorted)) + b"".join(main_sorted))
    toggles_now = pixo_records(composer.get("Menu", 0x278F))
    if word(toggles_now[-1], 12) != 2051 * 4 + 2 or any(word(r, 24) not in rank for r in toggles_now[:-1]):
        raise ValueError("Unexpected Settings Main Menu 0x278F layout for the Main Menu order")
    toggles_sorted = sorted(toggles_now[:-1], key=lambda r: rank[word(r, 24)]) + [toggles_now[-1]]
    composer.put("Menu", 0x278F, struct.pack("<I", len(toggles_sorted)) + b"".join(toggles_sorted))

    # 7. Music menu and Settings -> Music Menu in the same order (item numbers; see
    #    MUSIC_MENU_STOCK for what each number is). Rows are found by key, so order is free.
    item_of_key = {key: item for item, key in music_keys}
    music_now = pixo_records(composer.get("Menu", 0x25EE))
    music_sorted = sorted(music_now, key=lambda r: MUSIC_MENU_ORDER.index(item_of_key[_row_key(r)]))
    composer.put("Menu", 0x25EE, struct.pack("<I", len(music_sorted)) + b"".join(music_sorted))
    mset_now = pixo_records(composer.get("Menu", MUSIC_MENU_LIST))
    mset_sorted = sorted(mset_now, key=lambda r: MUSIC_MENU_ORDER.index(word(r, 24) - MUSIC_MENU_PROP0))
    composer.put("Menu", MUSIC_MENU_LIST, struct.pack("<I", len(mset_sorted)) + b"".join(mset_sorted))

    info = {
        "feature": "lite_menus",
        "music_rows": len(music_new),
        "music_menu_settings_rows": len(toggles),
        "playing_queue_rows": have_queue,
        "tcmd_atoms": new_atoms,
        "tcmd_patched": [1731, 1924],
        "otg_sheets": otg_sheets,
    }
    composer.change_log.append(info)
    return info


def mutate_browse_backstack_resources(composer: PixoResourceComposer) -> dict:
    """Switch Browse unwind calls to modal-only pop 1720(sym(1712)) and add 3-row Album sheet 0x61AD..0x61AE."""
    if "np_atoms" not in composer.meta:
        raise ValueError("browse_backstack requires np_actions resource state (np_atoms)")
    _, _, np_album, np_artist, np_parents = composer.meta["np_atoms"]

    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    old_np_unwind = tcmd_call(1720, tcmd_sym(np_parents))
    new_unwind = tcmd_call(1720, tcmd_sym(1712))

    enabled = set(composer.meta.get("enabled_features", ()))
    has_ba = "browse_actions" in enabled

    bb_album_screen = None
    ba_unwind_music = ba_browse_album = ba_browse_artist = None
    qa_album_screen = None
    root_rows = None

    if has_ba:
        for k in range(0x61AD, 0x61B0):
            for tag in composer.headers:
                if composer.has_key(tag, k):
                    raise ValueError(f"browse_backstack key {tag} 0x{k:04X} already allocated")
            for code in composer.locales:
                if composer.has_locale_str(code, k):
                    raise ValueError(f"browse_backstack locale {code!r} Str 0x{k:04X} already allocated")
        if "queue_actions_atoms" not in composer.meta or "browse_actions_atoms" not in composer.meta:
            raise ValueError("browse_backstack with browse_actions requires queue_actions_atoms and browse_actions_atoms")
        if "qa_stock_all_otg" not in composer.meta:
            raise ValueError("Missing qa_stock_all_otg in composer.meta")

        qa_album_screen, _ = composer.meta["queue_actions_atoms"]
        _, ba_unwind_music, ba_browse_album, ba_browse_artist = composer.meta["browse_actions_atoms"]
        stock_all_otg = composer.meta["qa_stock_all_otg"]

        root_rows = _append_root_view_row(composer, 0x2790, 0x61AE)
        v261a = bytearray(composer.get("View", 0x261A))
        if (
            len(v261a) != 96
            or word(v261a, 0) != 1
            or word(v261a, 8) != 0x1800
            or struct.unpack_from("<3I", v261a, 32) != (0, 0x80000002, 1)
        ):
            raise ValueError("Unexpected stock View 0x261A layout for browse_backstack")
        struct.pack_into("<II", v261a, 16, 0x61AD, 0xFFFFFFFF)
        composer.put("View", 0x61AE, bytes(v261a), require_new=True)

        v278d = composer.get("View", 0x278D)
        v278d_recs = pixo_records(v278d)
        if (
            len(v278d) != 84
            or len(v278d_recs) != 1
            or word(v278d_recs[0], 4) != 0x1780
            or word(v278d_recs[0], 12) != 0xFF1E
        ):
            raise ValueError("Unexpected stock View 0x278D layout for browse_backstack")
        composer.put("View", 0x61AD, v278d, require_new=True)

        m61a2_rows = pixo_records(composer.get("Menu", 0x61A2))
        if len(m61a2_rows) != 4:
            raise ValueError(f"Expected 4-row Menu 0x61A2 for browse_backstack, found {len(m61a2_rows)}")
        m61ad_rows = [m61a2_rows[0], m61a2_rows[1], m61a2_rows[3]]
        composer.put("Menu", 0x61AD, struct.pack("<I", 3) + b"".join(m61ad_rows), require_new=True)

        bb_album_screen = max(max_atom, 2287)
        composer.meta["browse_backstack_album_screen"] = bb_album_screen

        finish = b"\x43\x05"
        title = lambda key: tcmd_call(1751, tcmd_int(0x80), tcmd_int(key))
        sel_ee = lambda arg, keep=False: tcmd_method(0xEE, arg, owner=0x8B9, keep=keep)
        cond_ge0 = tcmd_op(0x56, 0) + b"\x3e\x17"
        cond_eq0 = tcmd_op(0x56, 0) + b"\x3e\x12"
        read_selected_row = (
            tcmd_method(0xA8, owner=0x8AA, keep=True) + tcmd_op(0x57, 0) + b"\x51"
        )
        bind_release_noop = tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)
        encoded = tcmd_int(-19) + tcmd_op(0x56, 0) + tcmd_int(2) + b"\x18\x1c"
        push_qa = tcmd_method(0x74, tcmd_sym(qa_album_screen), owner=0x8A9)
        push_bb = (
            tcmd_method(0x74, tcmd_sym(bb_album_screen), owner=0x8A9)
            + tcmd_op(0x06, 3 + len(push_qa))
        )
        branch_bb_qa = (
            tcmd_op(0x56, 1)
            + tcmd_int(2)
            + b"\x12"
            + tcmd_op(0x07, 3 + len(push_bb))
            + push_bb
            + push_qa
        )
        open_seq = title(0x6190) + branch_bb_qa + tcmd_call(1802)
        b3 = (
            sel_ee(encoded, keep=True)
            + tcmd_op(0x57, 1)
            + b"\x51"
            + tcmd_op(0x56, 1)
            + tcmd_op(0x07, 3 + len(open_seq))
            + open_seq
        )
        then_all = stock_all_otg + tcmd_op(0x06, 3 + len(b3))
        if_all_else_album = cond_eq0 + tcmd_op(0x07, 3 + len(then_all)) + then_all + b3
        inner_ge0 = (
            read_selected_row
            + cond_ge0
            + tcmd_op(0x07, 3 + len(if_all_else_album))
            + if_all_else_album
        )
        new_1946 = (
            tcmd_method(0x11D, owner=0x8B9, keep=True)
            + tcmd_op(0x07, 3 + len(inner_ge0))
            + inner_ge0
            + bind_release_noop
            + finish
        )

    old_ba_unwind = tcmd_call(1720, tcmd_sym(ba_unwind_music)) if ba_unwind_music is not None else b""
    updated_funcs: list[tuple[int, int, int, int, bytes]] = []
    rewritten: set[int] = set()
    for atom, argc, local, stack, code in orig_funcs:
        if atom in (np_album, np_artist):
            if code.count(old_np_unwind) != 1:
                raise ValueError(f"Expected 1 unwind call in np atom {atom}, got {code.count(old_np_unwind)}")
            code = code.replace(old_np_unwind, new_unwind, 1)
            rewritten.add(atom)
        elif has_ba and atom in (ba_browse_album, ba_browse_artist):
            if code.count(old_ba_unwind) != 1:
                raise ValueError(f"Expected 1 unwind call in ba atom {atom}, got {code.count(old_ba_unwind)}")
            code = code.replace(old_ba_unwind, new_unwind, 1)
            rewritten.add(atom)
        elif has_ba and atom == 1946:
            if (argc, local, stack) != (1, 2, 6):
                raise ValueError(f"Unexpected queue_actions Atom 1946 header {(argc, local, stack)}")
            argc, local, stack, code = 1, 2, 6, new_1946
            rewritten.add(atom)
        updated_funcs.append((atom, argc, local, stack, code))

    expected_rewrites = {np_album, np_artist} | ({ba_browse_album, ba_browse_artist, 1946} if has_ba else set())
    if rewritten != expected_rewrites:
        raise ValueError(f"browse_backstack TCmd rewrite mismatch: {sorted(rewritten)} != {sorted(expected_rewrites)}")

    added = []
    new_max_atom = max_atom
    new_explicit = explicit_ids
    if has_ba:
        assert bb_album_screen is not None
        added.append((bb_album_screen, 1, 0, 6, _np_screen_bytecode(0x61AE, call_atom=False)))
        new_max_atom = bb_album_screen + 1
        new_explicit = explicit_ids + (bb_album_screen,)

    composer.put(
        "TCmd",
        0x2380,
        tcmd_serialize(tcmd_blob, new_max_atom, head, new_explicit, footer, updated_funcs + added),
    )

    info = {
        "feature": "browse_backstack",
        "tcmd_rewrites": sorted(rewritten),
        "tcmd_atoms": [bb_album_screen] if bb_album_screen is not None else [],
        "views": ["0x61AD", "0x61AE"] if has_ba else [],
        "menus": ["0x61AD"] if has_ba else [],
        "root_view_rows": root_rows,
    }
    composer.change_log.append(info)
    return info


def mutate_up_next_resources(composer: PixoResourceComposer) -> dict:
    """Compose Live Playing Queue ListView + subtitle strip & 4/2-row Queue Options sheets (0x61F3..0x61FB, 0x61FD..0x61FE)."""
    for k in (*range(0x61F3, 0x61FC), 0x61FD, 0x61FE):
        for tag in composer.headers:
            if composer.has_key(tag, k):
                raise ValueError(f"up_next key {tag} 0x{k:04X} already allocated")
        for code in composer.locales:
            if composer.has_locale_str(code, k):
                raise ValueError(f"up_next locale {code!r} Str 0x{k:04X} already allocated")

    if not composer.has_key("View", 0x6199):
        raise ValueError("up_next requires play_next View 0x6199 marquee row")
    if not composer.has_key("Menu", 0x6102):
        raise ValueError("up_next requires np_actions Menu 0x6102")

    # 1. Register screen roots in View 0x250D (0x61F3 from 0x260E, 0x61F8 & 0x61FA from 0x261A)
    _append_root_view_row(composer, 0x260E, 0x61F3)
    _append_root_view_row(composer, 0x261A, 0x61F8)
    root_rows = _append_root_view_row(composer, 0x261A, 0x61FA)

    # 2. Virtual ListView screen hierarchy 0x61F3 -> 0x61F4 -> 0x61F5 -> (0x61F6 / 0x61F7)
    v260e = bytearray(composer.get("View", 0x260E))
    v260e_recs = pixo_records(bytes(v260e))
    if (
        len(v260e) != 184
        or len(v260e_recs) != 2
        or len(v260e_recs[0]) != 100
        or len(v260e_recs[1]) != 80
        or (word(v260e, 96), word(v260e, 116), word(v260e, 124)) != (
            0xFFFFFF4E,
            0x0000FF4E,
            0xFFFFFF4E,
        )
    ):
        raise ValueError("Unexpected stock View 0x260E layout for up_next")
    sub_rec = struct.pack(
        "<22I",
        84, 0x1580, 0x53747220, 0x61FE, 0x3300, 0, 0x01000800,
        0, 0x80000002, 0,
        0, 0x80000002, 0,
        0, 0x80000008, 18,
        0, 0x80000002, 0,
        0x25550000, 0, 4,
    )
    box_rec = struct.pack(
        "<19I",
        72, 0x1080, 0x4E6F6E65, 0, 0xFFFFFFFF, 0, 0x8800,
        0, 0x300, 0,
        0, 0x80000002, 0,
        0, 0x80000008, 1,
        0, 0x80000002, 0,
    )
    sb_rec = bytearray(v260e_recs[0])
    struct.pack_into("<3I", sb_rec, 28, 0, 0x300, 0)
    struct.pack_into("<I", sb_rec, 92, 0x000061F4)
    vp_rec = bytearray(v260e_recs[1])
    struct.pack_into("<I", vp_rec, 12, 0x000061F4)
    struct.pack_into("<I", vp_rec, 20, 0x000061F4)
    struct.pack_into("<3I", vp_rec, 28, 0, 0x100, 0)
    composer.put(
        "View",
        0x61F3,
        struct.pack("<I", 4) + sub_rec + box_rec + bytes(sb_rec) + bytes(vp_rec),
        require_new=True,
    )

    vff4e = bytearray(composer.get("View", 0xFFFFFF4E))
    if (
        len(vff4e) != 96
        or word(vff4e, 0) != 1
        or word(vff4e, 8) != 0x1700
        or word(vff4e, 16) != 0x3301
        or word(vff4e, 20) != 0x3300
    ):
        raise ValueError("Unexpected stock View 0xFFFFFF4E layout for up_next")
    struct.pack_into("<I", vff4e, 16, 0x000061F5)
    composer.put("View", 0x61F4, bytes(vff4e), require_new=True)

    s3301_off, s3301_sz = composer.orig_entries["View"][0x3301]
    stock_v3301 = composer.base_osos[s3301_off : s3301_off + s3301_sz]
    v3301_recs = pixo_records(stock_v3301)
    if (
        len(stock_v3301) != 84
        or len(v3301_recs) != 1
        or len(v3301_recs[0]) != 80
        or word(v3301_recs[0], 4) != 0x1780
        or word(v3301_recs[0], 12) != 0xFF4D
    ):
        raise ValueError("Unexpected stock View 0x3301 layout for up_next")
    rec_norm = bytearray(v3301_recs[0])
    struct.pack_into("<I", rec_norm, 12, 0x000061F6)
    rec_sel = bytearray(v3301_recs[0])
    struct.pack_into("<I", rec_sel, 12, 0x000061F7)
    composer.put(
        "View",
        0x61F5,
        struct.pack("<I", 2) + bytes(rec_norm) + bytes(rec_sel),
        require_new=True,
    )

    vff4d = composer.get("View", 0xFFFFFF4D)
    vff4d_recs = pixo_records(vff4d)
    if (
        len(vff4d) != 168
        or len(vff4d_recs) != 2
        or len(vff4d_recs[0]) != 76
        or word(vff4d_recs[0], 4) != 0x1280
        or word(vff4d_recs[0], 8) != 0x424D6170
        or word(vff4d_recs[0], 12) != 0x3368
        or len(vff4d_recs[1]) != 88
        or word(vff4d_recs[1], 4) != 0x1580
        or word(vff4d_recs[1], 8) != 0x53747220
        or word(vff4d_recs[1], 12) != 0x3367
    ):
        raise ValueError("Unexpected stock View 0xFFFFFF4D layout for up_next")
    icon_rec = bytearray(vff4d_recs[0])
    struct.pack_into("<I", icon_rec, 12, 0x000061F7)
    title_norm = bytearray(vff4d_recs[1])
    struct.pack_into("<I", title_norm, 12, 0x000061F6)
    composer.put(
        "View",
        0x61F6,
        struct.pack("<I", 2) + bytes(icon_rec) + bytes(title_norm),
        require_new=True,
    )

    title_sel = bytearray(title_norm)
    struct.pack_into("<II", title_sel, 0, 0x64, 0x3180)
    title_sel.extend(struct.pack("<4I", 140, 1250, 8, 25))
    composer.put(
        "View",
        0x61F7,
        struct.pack("<I", 2) + bytes(icon_rec) + bytes(title_sel),
        require_new=True,
    )

    # 3. 3-row (0x61F8/0x61F9) and 1-row (0x61FA/0x61FB) Queue Options sheets reusing View 0x6199 marquee
    v261a = composer.get("View", 0x261A)
    if (
        len(v261a) != 96
        or word(v261a, 0) != 1
        or word(v261a, 8) != 0x1800
        or struct.unpack_from("<3I", v261a, 32) != (0, 0x80000002, 1)
    ):
        raise ValueError("Unexpected stock View 0x261A layout for up_next")
    v278d = composer.get("View", 0x278D)
    v278d_recs = pixo_records(v278d)
    if (
        len(v278d) != 84
        or len(v278d_recs) != 1
        or len(v278d_recs[0]) != 80
        or word(v278d_recs[0], 4) != 0x1780
        or word(v278d_recs[0], 12) != 0xFF1E
    ):
        raise ValueError("Unexpected stock View 0x278D layout for up_next")
    sel_6199 = bytearray(v278d_recs[0])
    struct.pack_into("<I", sel_6199, 12, 0x00006199)
    list_2child_6199 = struct.pack("<I", 2) + v278d_recs[0] + bytes(sel_6199)
    for cont_id, list_id in ((0x61F8, 0x61F9), (0x61FA, 0x61FB)):
        cont = bytearray(v261a)
        struct.pack_into("<II", cont, 16, list_id, 0xFFFFFFFF)
        composer.put("View", cont_id, bytes(cont), require_new=True)
        composer.put("View", list_id, list_2child_6199, require_new=True)

    # 4. TCmd 0x2380: append 12 explicit atoms (un_open..un_leave)
    tcmd_blob = composer.get("TCmd", 0x2380)
    max_atom, head, _, _, explicit_ids, footer, orig_funcs = tcmd_parse(tcmd_blob)
    base = max(max_atom, 2287)
    (
        un_open,
        un_screen,
        un_click,
        un_hold,
        un_modal3,
        un_modal1,
        un_exec,
        un_move_next,
        un_remove,
        un_clear_upcoming,
        un_save_otg,
        un_leave,
    ) = range(base, base + 12)
    composer.meta["up_next_atoms"] = (
        un_open,
        un_screen,
        un_click,
        un_hold,
        un_modal3,
        un_modal1,
        un_exec,
        un_move_next,
        un_remove,
        un_clear_upcoming,
        un_save_otg,
        un_leave,
    )

    finish = b"\x43\x05"
    title = lambda key: tcmd_call(1751, tcmd_int(0x80), tcmd_int(key))
    sel_ee = lambda arg, keep=False: tcmd_method(0xEE, arg, owner=0x8B9, keep=keep)

    err_unavail = title(0x619A) + finish
    open_ok = (
        tcmd_call(1720, tcmd_sym(1712))
        + title(0x61F3)
        + tcmd_method(0x74, tcmd_sym(un_screen), owner=0x8A9)
        + tcmd_method(0x78, tcmd_sym(un_leave), owner=0x8A9)
        + finish
    )
    open_code = sel_ee(tcmd_int(-9), keep=True) + tcmd_op(0x07, 3 + len(open_ok)) + open_ok + err_unavail

    screen_code = (
        tcmd_call(1802)
        + tcmd_method(0x88, tcmd_int(0x261D), owner=0x8AA)
        + tcmd_call(1737, tcmd_sym(1712))
        + tcmd_call(1739, tcmd_sym(un_click))
        + tcmd_method(0x68, tcmd_int(2), tcmd_int(0x6F), tcmd_sym(un_hold), owner=0x8A9)
        + tcmd_call(1718, tcmd_int(0x61F3))
        + sel_ee(tcmd_int(-10))
        + finish
    )

    click_pop = tcmd_call(1712, b"\x42")
    click_code = sel_ee(tcmd_int(-11), keep=True) + tcmd_op(0x07, 3 + len(click_pop)) + click_pop + finish

    bind_release_noop = tcmd_method(0x68, tcmd_int(3), tcmd_int(0x6F), tcmd_sym(1740), owner=0x8A9)
    case2_body = (
        title(0x61F4)
        + tcmd_method(0x74, tcmd_sym(un_modal1), owner=0x8A9)
        + tcmd_call(1802)
    )
    case2 = tcmd_op(0x56, 0) + tcmd_int(2) + b"\x12" + tcmd_op(0x07, 3 + len(case2_body)) + case2_body
    case1_body = (
        title(0x61F4)
        + tcmd_method(0x74, tcmd_sym(un_modal3), owner=0x8A9)
        + tcmd_call(1802)
        + tcmd_op(0x06, 3 + len(case2))
    )
    case1 = tcmd_op(0x56, 0) + tcmd_int(1) + b"\x12" + tcmd_op(0x07, 3 + len(case1_body)) + case1_body
    hold_code = (
        sel_ee(tcmd_int(-12), keep=True)
        + tcmd_op(0x57, 0)
        + b"\x51"
        + case1
        + case2
        + bind_release_noop
        + finish
    )

    def _modal_screen_code(view_id: int) -> bytes:
        return (
            tcmd_call(1744)
            + tcmd_call(1802)
            + tcmd_method(0x88, tcmd_int(0x261D), owner=0x8AA)
            + tcmd_call(1718, tcmd_int(view_id))
            + finish
        )

    ok_pop = tcmd_call(1712, b"\x42") + finish
    exec_code = (
        sel_ee(tcmd_op(0x54, 0), keep=True)
        + tcmd_op(0x07, 3 + len(ok_pop))
        + ok_pop
        + err_unavail
    )

    un_op_save_otg_expr = tcmd_int(0x5000) + tcmd_int(12) + b'\x18"' + tcmd_int(-1) + b"\x1c"
    un_op_leave_expr = tcmd_int(0x5000) + tcmd_int(12) + b'\x18"' + tcmd_int(-2) + b"\x1c"
    leave_code = sel_ee(un_op_leave_expr) + tcmd_call(1802) + finish
    added = [
        (un_open, 1, 0, 6, open_code),
        (un_screen, 1, 0, 6, screen_code),
        (un_click, 1, 0, 6, click_code),
        (un_hold, 1, 1, 6, hold_code),
        (un_modal3, 1, 0, 6, _modal_screen_code(0x61F8)),
        (un_modal1, 1, 0, 6, _modal_screen_code(0x61FA)),
        (un_exec, 1, 0, 6, exec_code),
        (un_move_next, 1, 0, 6, tcmd_call(un_exec, tcmd_int(-13)) + finish),
        (un_remove, 1, 0, 6, tcmd_call(un_exec, tcmd_int(-14)) + finish),
        (un_clear_upcoming, 1, 0, 6, tcmd_call(un_exec, tcmd_int(-15)) + finish),
        (un_save_otg, 1, 0, 6, tcmd_call(un_exec, un_op_save_otg_expr) + finish),
        (un_leave, 1, 0, 6, leave_code),
    ]
    new_explicit = explicit_ids + tuple(range(base, base + 12))
    new_tcmd = tcmd_serialize(
        tcmd_blob,
        un_leave + 1,
        head,
        new_explicit,
        footer,
        list(orig_funcs) + added,
    )
    validate_tcmd_profile(composer.base_osos, new_tcmd, target=composer.target)
    composer.put("TCmd", 0x2380, new_tcmd)

    # 5. Menu 0x61F9 (4 rows) & Menu 0x61FB (2 rows), plus splice 0x61F3 into NP Hold-Center menus
    music_rows = pixo_records(composer.get("Menu", 0x25EE))
    if not music_rows:
        raise ValueError("Empty stock Menu 0x25EE")
    m61f9_rows = [
        _make_action_row(music_rows[0], un_move_next, 0x61F5),
        _make_action_row(music_rows[0], un_remove, 0x61F6),
        _make_action_row(music_rows[0], un_clear_upcoming, 0x61F7),
        _make_action_row(music_rows[0], un_save_otg, 0x61FD),
    ]
    m61fb_rows = [
        _make_action_row(music_rows[0], un_clear_upcoming, 0x61F7),
        _make_action_row(music_rows[0], un_save_otg, 0x61FD),
    ]
    composer.put("Menu", 0x61F9, struct.pack("<I", 4) + b"".join(m61f9_rows), require_new=True)
    composer.put("Menu", 0x61FB, struct.pack("<I", 2) + b"".join(m61fb_rows), require_new=True)

    pq_row = _make_action_row(music_rows[0], un_open, 0x61F3)
    updated_np_menus: dict[str, int] = {}
    for mid in (0x6102, 0x6109):
        if composer.has_key("Menu", mid):
            mrows = pixo_records(composer.get("Menu", mid))
            new_mrows = [pq_row] + mrows
            composer.put("Menu", mid, struct.pack("<I", len(new_mrows)) + b"".join(new_mrows))
            updated_np_menus[f"0x{mid:04X}"] = len(new_mrows)
    for mid in (0x6162, 0x6165):
        if composer.has_key("Menu", mid):
            mrows = pixo_records(composer.get("Menu", mid))
            new_mrows = [pq_row] + mrows
            composer.put("Menu", mid, struct.pack("<I", len(new_mrows)) + b"".join(new_mrows))
            updated_np_menus[f"0x{mid:04X}"] = len(new_mrows)

    # 6. MAIN Str entries 0x61F3..0x61F7, 0x61FD..0x61FE
    main_strs = (
        (0x61F3, b"Queue\x00"),  # lite: the user calls it "Queue" everywhere
        (0x61F4, b"Queue Options\x00"),
        (0x61F5, b"Move to Play Next\x00"),
        (0x61F6, b"Remove from Queue\x00"),
        (0x61F7, b"Clear Upcoming\x00"),
        (0x61FD, b"Save to On-The-Go\x00"),
        (0x61FE, b"left\x00"),
    )
    for key, blob in main_strs:
        composer.put("Str ", key, blob, require_new=True)

    info = {
        "feature": "up_next",
        "root_view_rows": root_rows,
        "views": [f"0x{k:04X}" for k in range(0x61F3, 0x61FC)],
        "menus": ["0x61F9", "0x61FB", *sorted(updated_np_menus)],
        "menu_counts": updated_np_menus,
        "str_ids": [f"0x{k:04X}" for k, _ in main_strs],
        "tcmd_atoms": [un_open, un_leave],
    }
    composer.change_log.append(info)
    return info


def mutate_display_opts_resources(composer: PixoResourceComposer) -> dict:
    """Insert inline cycle rows for Now Playing (0x61BE) & Text Speed (0x61BF) into Settings Menu 0x278D."""
    enabled = set(composer.meta.get("enabled_features", ()))
    with_av = "album_view" in enabled
    with_ms = "menu_scroll" in enabled
    if not with_av and not with_ms:
        return {}

    active_keys: list[int] = []
    if with_av:
        active_keys.extend((0x61BE, 0x618C, 0x618D))
    if with_ms:
        active_keys.extend((0x61BF, 0x61C1, 0x61C2, 0x618E, 0x618F))

    for k in active_keys:
        for tag in ("View", "Menu", "Str "):
            if composer.has_key(tag, k):
                raise ValueError(f"display_opts key {tag} 0x{k:04X} already allocated")
        for code in composer.locales:
            if composer.has_locale_str(code, k):
                raise ValueError(f"display_opts locale {code!r} Str 0x{k:04X} already allocated")

    rows = pixo_records(composer.get("Menu", 0x278D))
    al_idxs = [i for i, r in enumerate(rows) if len(r) == 40 and word(r, 24) == 0x6150]
    bl_idxs = [i for i, r in enumerate(rows) if len(r) == 40 and word(r, 24) == 0x27A3]
    repeat_matches = [r for r in rows if len(r) == 40 and word(r, 24) == 0x27B9]
    if len(al_idxs) == 1:
        insert_at = al_idxs[0] + 1
    elif len(al_idxs) == 0 and len(bl_idxs) == 1:
        insert_at = bl_idxs[0] + 1
    else:
        raise ValueError(
            f"Unexpected Settings Menu 0x278D layout for display_opts (alarm={al_idxs}, backlight={bl_idxs})"
        )
    if len(repeat_matches) != 1:
        raise ValueError(f"Unexpected Settings Menu 0x278D Repeat count ({len(repeat_matches)})")
    template = repeat_matches[0]
    if (word(template, 4), word(template, 8), word(template, 12), word(template, 28)) != (
        0x26,
        0x1B42,
        2007 * 4 + 2,
        0x2780,
    ):
        raise ValueError("Unexpected Settings Menu 0x278D Repeat template row")

    added_rows: list[bytes] = []
    prop_ids: list[int] = []
    if with_av:
        prop_ids.append(0x61BE)
    if with_ms:
        prop_ids.append(0x61BF)
    for key in prop_ids:
        row = bytearray(template)
        for off, val in ((16, 0), (20, key), (24, key), (32, key)):
            struct.pack_into("<I", row, off, val)
        added_rows.append(bytes(row))

    new_278d = rows[:insert_at] + added_rows + rows[insert_at:]
    composer.put("Menu", 0x278D, struct.pack("<I", len(new_278d)) + b"".join(new_278d))

    entries: list[tuple[int, bytes]] = []
    if with_av:
        entries.extend((
            (0x61BE, b"Now Playing\x00"),
            (0x618C, b"3 Lines\x00"),
            (0x618D, b"2 Lines\x00"),
        ))
    if with_ms:
        entries.extend((
            (0x61BF, b"Text Speed\x00"),
            (0x61C1, b"Normal\x00"),
            (0x61C2, b"Slow\x00"),
            (0x618E, b"Fast\x00"),
            (0x618F, b"Faster\x00"),
        ))
    for key, blob in entries:
        composer.put("Str ", key, blob, require_new=True)

    info = {
        "feature": "display_opts",
        "menu": "0x278D",
        "insert_at": insert_at,
        "menu_278d_rows": len(new_278d),
        "prop_ids": [f"0x{k:04X}" for k in prop_ids],
        "str_ids": [f"0x{k:04X}" for k, _ in entries],
    }
    composer.change_log.append(info)
    return info


def build_album_view_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for Now Playing Line 3 Album View (0B code/tail)."""
    return FeatureSpec(
        name="album_view",
        resource_mutator=mutate_album_view_resources,
    )


def build_gapless_feature(with_letters: bool = False) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 gapless PCM/DAC + ALAC continuity."""
    gdir = PATCHES_DIR / "gapless"
    idir = gdir / "inline"

    # Expected 23 original words at 0x0A2074..0x0A20CC (request_alloc)
    req_alloc_expected = (
        0xE3A00000, 0xE58D0238, 0xE59D0030, 0xE3100004,
        0x03A00001, 0x058D0238, 0xE1580006, 0x81A08006,
        0xE3A00FAF, 0xEBFFD18D, 0xE1B04000, 0x03E0606B,
        0x0A000046, 0xE59D0244, 0xE2842F9B, 0xE584029C,
        0xE59D3238, 0xE5D50011, 0xE1A00E80, 0xE3500000,
        0xB59F1108, 0xE28D0014, 0xA3A01000,
    )

    # Expected 25 original words at 0x0B0690..0x0B06F0 (mhit_import)
    mhit_expected = (
        0xE2843024, 0xE58D35A4, 0xE2843030, 0xE58D35A0,
        0xE2843034, 0xE58D359C, 0xE2843028, 0xE58D3598,
        0xE2843038, 0xE58D3594, 0xE284303C, 0xE58D3590,
        0xE2843040, 0xE2842044, 0xE28D1E59, 0xE901000C,
        0xE2843048, 0xE58D3584, 0xE284304C, 0xE58D3580,
        0xE2843050, 0xE28D1E58, 0xE2840054, 0xE9010009,
        0xE3A09000,
    )

    child_fields = (
        (0x0B07E0, 0xE59D35A4, "r3", 0x24),
        (0x0B080C, 0xE59D35A0, "r3", 0x30),
        (0x0B0838, 0xE59D359C, "r3", 0x34),
        (0x0B084C, 0xE59D3598, "r3", 0x28),
        (0x0B0878, 0xE59D3594, "r3", 0x38),
        (0x0B088C, 0xE59D3590, "r3", 0x3C),
        (0x0B08B8, 0xE59D358C, "r3", 0x40),
        (0x0B08CC, 0xE59D3588, "r3", 0x44),
        (0x0B0940, 0xE59D2588, "r2", 0x44),
        (0x0B0954, 0xE59D3584, "r3", 0x48),
        (0x0B0968, 0xE59D3580, "r3", 0x4C),
        (0x0B097C, 0xE59D357C, "r3", 0x50),
        (0x0B0990, 0xE59D3578, "r3", 0x54),
    )

    insn_edits = (
        []
        if with_letters
        else [
            InsnEdit(0x0872C0, 0xE3A000EC, "mov r0, #0xfc"),
            InsnEdit(0x0D2B20, 0xE3A020EC, "mov r2, #0xfc"),
        ]
    ) + [
        InsnEdit(off, exp, f"add {reg}, r4, #0x{fld:x}")
        for off, exp, reg, fld in child_fields
    ]

    branch_hooks = (
        BranchHook(0x085330, 0xE1A00006, "gapless_monitor_request", "bl"),
        BranchHook(0x08549C, 0xEB00735F, "gapless_early_advance_guard", "bl"),
        BranchHook(0x0854DC, 0xEB00734F, "gapless_eof_advance_guard", "bl"),
        BranchHook(0x0A41DC, 0xE5C682B6, "gapless_retire_request", "bl"),
        BranchHook(0x0A21F8, 0xEB00CCC1, "gapless_dispose_request", "bl"),
        BranchHook(0x0A22BC, 0x15D002B8, "gapless_defer_old_request", "blne"),
        BranchHook(0x0A20F8, 0xEB00CAEE, "gapless_stage_successor", "bl"),
        BranchHook(0x0D3E10, 0xE1A01008, "gapless_mp3_probe_hook", "b"),
        BranchHook(0x10CCEC, 0xEB000258, "gapless_decoder_command", "bl"),
        BranchHook(0x10CD60, 0xE3500000, "gapless_check_file_result", "bl"),
        BranchHook(0x10CDD0, 0xE1500001, "gapless_match_decoder", "bl"),
        BranchHook(0x10CE54, 0xEB0003A1, "gapless_cleanup_source", "bl"),
        BranchHook(0x10D468, 0xE59D1068, "gapless_classify_eof", "bl"),
        BranchHook(0x10D4B8, 0xEB000234, "gapless_drain_at_eof", "bl"),
        BranchHook(0x10A024, 0xEB00C536, "gapless_reset_output_pointers", "bl"),
        BranchHook(0x143D08, 0xEB000377, "gapless_configure_ring", "bl"),
        BranchHook(0x14173C, 0x83A00008, "gapless_limit_primary_slots", "bhi"),
        BranchHook(0x10D380, 0xEB004D13, "gapless_reset_decoder_output", "bl"),
        BranchHook(0x10D388, 0xE5880940, "gapless_clear_running", "bl"),
        BranchHook(0x10D39C, 0xEBFC4E21, "gapless_trim_start_hook", "bl"),
        BranchHook(0x04DB04, 0xE5942058, "gapless_alac_decoded_hook", "bl"),
        BranchHook(0x151364, 0xE1A05000, "gapless_trim_worker_hook", "bl"),
        BranchHook(0x12A4C0, 0xE1A02007, "gapless_trim_submit_hook", "b"),
        BranchHook(0x12AB60, 0xEBFBD83C, "gapless_trim_release_hook", "bl"),
        BranchHook(0x10DD90, 0xE92D4010, "gapless_trim_finish_hook", "b"),
        BranchHook(0x10DDA4, 0xEB0056C9, "gapless_trim_finish_poll_hook", "bl"),
        BranchHook(0x151468, 0xEBFF3C22, "gapless_trim_account_hook", "bl"),
        BranchHook(0x10DC9C, 0xE92D4010, "gapless_trim_select_hook", "b"),
        BranchHook(0x11AEF8, 0xEB0023B2, "gapless_trim_state_hook", "bl"),
        # Engine binding hooks (0x0A209C is assembled inside request_alloc_141.S)
        BranchHook(0x0D4C84, 0xEB00A3C8, "gapless_file_append", "bl"),
        BranchHook(0x0D4C54, 0xEB00A3D4, "gapless_cached_file_append", "bl"),
        BranchHook(0x0FBB84, 0xEBFFB561, "gapless_make_file_node", "bl"),
        BranchHook(0x0FBC0C, 0xE3A00001, "gapless_note_append", "bl"),
        BranchHook(0x10B074, 0xEBFBD41C, "gapless_bind_selection", "bl"),
    )

    overlay_jumps = (
        OverlayJump(0x32E19C, 0xE5940E80, 0xEBFFFE9B, "gapless_trim_publish_hook"),
        OverlayJump(0x32DE3C, 0xE595131C, 0xE1A0F002, "gapless_trim_seek_message_hook"),
        OverlayJump(0x32DE94, 0xE595131C, 0xE1A0F002, "gapless_trim_seek_message_hook"),
        OverlayJump(0x32E114, 0xE59419C0, 0xE1A0F002, "gapless_trim_seek_timer_hook"),
    )

    inline_blocks = (
        InlineBlock(0x0A2074, idir / "request_alloc_141.S", req_alloc_expected),
        InlineBlock(0x0B0690, idir / "mhit_import_141.S", mhit_expected),
    )

    keep_syms = tuple(
        sorted(
            {h.symbol for h in branch_hooks}
            | {j.symbol for j in overlay_jumps}
            | {"gapless_store_request_timing", "gapless_advance_is_stale"}
        )
    )

    return FeatureSpec(
        name="gapless",
        c_sources=(
            gdir / "clip_pcm.c",
            gdir / "lame_timing.c",
            gdir / "mp3_origin.c",
            gdir / "tx_span.c",
            gdir / "trim.c",
        ),
        asm_sources=(
            gdir / "mp3_origin_hook.S",
            gdir / "copy_frames.S",
            gdir / "alac_hooks.S",
            gdir / "engine_binding.S",
            gdir / "handoff.S",
            gdir / "trim_hooks.S",
        ),
        include_dirs=(gdir,),
        defines=("GAPLESS_STOCK_STRIDE", "GAPLESS_TRIM"),
        keep_symbols=keep_syms,
        branch_hooks=branch_hooks,
        overlay_jumps=overlay_jumps,
        inline_blocks=inline_blocks,
        insn_edits=insn_edits,
        defsyms={
            "FW_MALLOC": 0x000966D4,
            "FW_REQUEST_ALLOC_ERR": 0x000A21C4,
            "FW_MHIT_LOOP_TEST": 0x000B0A44,
        },
    )


def build_menu_scroll_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 highlighted-name menu scroll resources."""
    return FeatureSpec(
        name="menu_scroll",
        resource_mutator=mutate_menu_scroll_resources,
    )


def build_artists_comp_feature() -> FeatureSpec:
    """Return the FeatureSpec for Compilations: Settings toggle, Artists filter, Music -> Compilations."""
    adir = PATCHES_DIR / "artists_comp"
    return FeatureSpec(
        name="artists_comp",
        c_sources=(adir / "compilations.c",),
        asm_sources=(adir / "artists_comp_hooks.S",),
        keep_symbols=(
            "artists_filter_hook",
            "artists_all_guard",
            "compilations_artist_match_hook",
            "compilations_settings_get_hook",
            "compilations_settings_set_hook",
            "compilations_script",
            "compilations_set",
            "compilations_get",
            "compilations_playlist_count_hook",
        ),
        branch_hooks=(
            BranchHook(0x048E38, 0xE28D2008, "artists_filter_hook", "b"),
            BranchHook(0x0BEB30, 0x0A00000D, "artists_all_guard", "beq"),
            BranchHook(0x04C6A8, 0xEBFFD18B, "compilations_artist_match_hook", "bl"),
            BranchHook(0x0C8364, 0xEBFE98C8, "compilations_playlist_count_hook", "bl"),
        ),
        resource_mutator=mutate_artists_comp_resources,
    )


def build_hold_menu_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 Hold Menu -> Main Menu."""
    return FeatureSpec(
        name="hold_menu",
        resource_mutator=mutate_hold_menu_resources,
    )


def build_perf_fixes_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 perf/reliability fixes (excluding Phase 5 album_index_fast)."""
    pdir = PATCHES_DIR / "perf_fixes"
    about_expected = (
        0xE28D3004, 0xE58D3000, 0xE1A04000, 0xE3A00001,
        0xE3A03000, 0xE3A02080, 0xE3A01041, 0xEB02B38A,
    )
    return FeatureSpec(
        name="perf_fixes",
        c_sources=(pdir / "playlist_cache.c", pdir / "wheel_recovery.c"),
        asm_sources=(pdir / "script_globals.S",),
        keep_symbols=(
            "ipod141_playlist_invalidate",
            "ipod141_script_globals",
            "wheel_post",
            "wheel_reject",
        ),
        branch_hooks=(
            BranchHook(0x0511B4, 0xE92D4038, "ipod141_playlist_invalidate", "b"),
            BranchHook(0x08FB28, 0xE59F210C, "ipod141_script_globals", "b"),
            BranchHook(0x0AB184, 0xEBFFEB46, "wheel_post", "bl"),
            BranchHook(0x08A8C8, 0xEB00830C, "wheel_reject", "bl"),
        ),
        inline_blocks=(
            InlineBlock(0x072C60, pdir / "inline" / "about_version_141.S", about_expected),
        ),
        insn_edits=(InsnEdit(0x072C88, 0xE28D0004, "nop"),),
        defsyms={"FW_ABOUT_CONT": 0x00072C80},
    )


def build_np_actions_feature(
    with_browse_backstack: bool = False,
    with_compilations: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 Hold-Center Now Playing actions."""
    ptr_edits: list[PtrEdit] = []
    ptr_edits.append(PtrEdit(0x1C7EBC, 0x000BEAFC, "actions_artist"))
    ptr_edits.append(PtrEdit(0x1C7EC4, 0x000BE920, "actions_album"))
    defines = ("FEATURE_BROWSE_BACKSTACK",) if with_browse_backstack else ()
    if with_compilations:
        defines += ("FEATURE_COMPILATIONS",)
    return FeatureSpec(
        name="np_actions",
        c_sources=(PATCHES_DIR / "np_actions" / "actions.c",),
        defines=defines,
        keep_symbols=("actions_artist", "actions_album"),
        ptr_edits=tuple(ptr_edits),
        resource_mutator=mutate_np_actions_resources,
    )


def build_letters_scroll_feature(
    with_hotpaths: bool = False,
    with_artist_chrono: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 alphabet & Main Songs quick scroll."""
    qdir = PATCHES_DIR / "quick_scroll"
    branch_hooks = [
        BranchHook(0x0B0A20, 0xE59D0414, "letters_import_sort_hook", "b"),
        BranchHook(0x03CA9C, 0xEB01452A, "songs_title_hook", "bl"),
        BranchHook(0x048DB0, 0xEB013645, "letters_index_alloc", "bl"),
        BranchHook(0x048F54, 0xE5950A70, "letters_index_finish", "b"),
        BranchHook(0x082494, 0xEB019ED6, "letters_alloc_hook", "b"),
        BranchHook(0x0FA70C, 0x1BFFF21C, "letters_accel_destroy", "blne"),
    ]
    if not with_hotpaths:
        branch_hooks.append(BranchHook(0x048F38, 0xE1A00004, "letters_index_accept", "b"))
    if not with_artist_chrono:
        branch_hooks.append(BranchHook(0x0824F0, 0xE3550000, "letters_wheel_hook", "b"))

    rel_vtable_edits = [
        RelVtableEdit(0x028E48, 0x028E24, 0x000546A4, "letters_event"),
        RelVtableEdit(0x028EB8, 0x028E24, 0x00076578, "letters_visibility"),
        RelVtableEdit(0x028F84, 0x028E24, 0x00052454, "letters_key"),
    ]
    rel_vtable_edits.append(
        RelVtableEdit(0x028E84, 0x028E24, 0x00031CE0, "letters_draw")
    )

    return FeatureSpec(
        name="letters_scroll",
        c_sources=(
            qdir / "sort_letters.c",
            qdir / "song_scroll.c",
            qdir / "letters.c",
        ),
        asm_sources=(qdir / "letters_hooks.S",),
        include_dirs=(qdir,),
        keep_symbols=(
            "letters_import_sort_hook",
            "songs_title_hook",
            "letters_index_alloc",
            "letters_index_accept",
            "letters_index_accept_store",
            "letters_index_finish",
            "letters_alloc_hook",
            "letters_wheel_hook",
            "letters_accel_destroy",
            "letters_event",
            "letters_draw",
            "letters_visibility",
            "letters_key",
            "letters_wheel",
            "letters_close",
            "songs_reveal_top",
            "songs_fast_target",
            "letter_map",
        ),
        branch_hooks=tuple(branch_hooks),
        insn_edits=(
            InsnEdit(0x0872C0, 0xE3A000EC, "mov r0, #0x100"),
            InsnEdit(0x0D2B20, 0xE3A020EC, "mov r2, #0x100"),
        ),
        rel_vtable_edits=tuple(rel_vtable_edits),
    )


def build_scroll_hotpaths_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 Album index ASCII/host-hint fast path."""
    qdir = PATCHES_DIR / "quick_scroll"
    return FeatureSpec(
        name="scroll_hotpaths",
        asm_sources=(qdir / "album_index_fast.S",),
        keep_symbols=("album_index_accept",),
        branch_hooks=(
            BranchHook(0x048F38, 0xE1A00004, "album_index_accept", "b"),
        ),
    )


def build_lcd_serialization_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 HD66753 LCD mutex serialization."""
    cdir = PATCHES_DIR / "lcd_serialization"
    return FeatureSpec(
        name="lcd_serialization",
        c_sources=(cdir / "lcd_serialization.c",),
        asm_sources=(cdir / "lcd_serialization.S",),
        keep_symbols=(
            "lcd_display_start",
            "lcd_pool_reset",
            "lcd_redraw",
            "lcd_init",
            "lcd_display_mode",
            "lcd_suspend",
            "lcd_power",
            "lcd_contrast",
            "lcd_mutex",
        ),
        branch_hooks=(
            BranchHook(0x0393D8, 0xEB023BF4, "lcd_display_start", "bl"),
            BranchHook(0x0AC56C, 0xEBFF5CC0, "lcd_pool_reset", "bl"),
            BranchHook(0x0BD46C, 0xE92D47F0, "lcd_redraw", "b"),
            BranchHook(0x14B478, 0xE92D40F8, "lcd_init", "b"),
            BranchHook(0x14B698, 0xE59F0034, "lcd_display_mode", "b"),
            BranchHook(0x14B758, 0xE59F0024, "lcd_suspend", "b"),
            BranchHook(0x14B788, 0xE59F10D8, "lcd_power", "b"),
            BranchHook(0x14B8E4, 0xE92D4070, "lcd_contrast", "b"),
        ),
    )


def build_about_battery_feature(with_header_battery: bool = False) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 Settings -> About live battery percentage."""
    bdir = PATCHES_DIR / "about_battery"
    cdir = PATCHES_DIR / "common"
    keep_syms = [
        "about_battery_get_prop_hook",
        "about_battery_notify_hook",
        "about_battery_format",
    ]
    if not with_header_battery:
        keep_syms.extend((
            "g_batt_state",
            "batt_adc_q4_to_pct",
            "batt_pct_poll_sample",
            "batt_pct_get_current",
        ))
    return FeatureSpec(
        name="about_battery",
        c_sources=(
            (bdir / "about_battery.c",)
            if with_header_battery
            else (cdir / "battery_pct.c", bdir / "about_battery.c")
        ),
        asm_sources=(bdir / "about_battery_hooks.S",),
        include_dirs=(cdir,),
        defines=("ABOUT_BATTERY_WITH_HEADER_BATTERY",) if with_header_battery else (),
        keep_symbols=tuple(keep_syms),
        branch_hooks=(
            ()
            if with_header_battery
            else (
                BranchHook(0x071710, 0xE3A07000, "about_battery_get_prop_hook", "b"),
                BranchHook(0x099DB8, 0xEA00FBB2, "about_battery_notify_hook", "b"),
            )
        ),
        resource_mutator=mutate_about_battery_resources,
    )


def build_play_next_feature(
    with_gapless: bool = False,
    with_queue_actions: bool = False,
    with_browse_actions: bool = False,
    with_artist_chrono: bool = False,
    with_browse_backstack: bool = False,
    with_up_next: bool = False,
    with_playlist_actions: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 track-list Hold-Center Play Next."""
    defines: list[str] = []
    keep_syms = ["play_next_dispatch"]
    if with_gapless:
        defines.append("PLAY_NEXT_WITH_GAPLESS")
    if with_queue_actions:
        defines.append("PLAY_NEXT_WITH_QUEUE_ACTIONS")
    if with_browse_actions:
        defines.append("PLAY_NEXT_WITH_BROWSE_ACTIONS")
        if with_browse_backstack:
            defines.append("PLAY_NEXT_WITH_BROWSE_BACKSTACK")
    if with_artist_chrono:
        defines.append("PLAY_NEXT_WITH_ARTIST_CHRONO")
    if with_playlist_actions:
        defines.append("PLAY_NEXT_WITH_PLAYLIST_ACTIONS")
    if with_up_next:
        defines.append("PLAY_NEXT_WITH_UP_NEXT")
        keep_syms.append("play_next_detach_otg_queue")
    return FeatureSpec(
        name="play_next",
        c_sources=(PATCHES_DIR / "play_next" / "play_next.c",),
        defines=tuple(defines),
        keep_symbols=tuple(keep_syms),
        ptr_edits=(PtrEdit(0x1C7EDC, 0x000ABD98, "play_next_dispatch"),),
        resource_mutator=mutate_play_next_resources,
    )


def build_playlist_actions_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for the Music -> Playlists Hold-Center action sheet."""
    return FeatureSpec(
        name="playlist_actions",
        resource_mutator=mutate_playlist_actions_resources,
    )


def build_queue_actions_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 Play Last & Album-list Hold-Center queue actions."""
    return FeatureSpec(
        name="queue_actions",
        resource_mutator=mutate_queue_actions_resources,
    )


def build_browse_actions_feature() -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 Track/OTG/Album Hold-Center Browse Album & Artist."""
    return FeatureSpec(
        name="browse_actions",
        resource_mutator=mutate_browse_actions_resources,
    )


def build_header_battery_feature(
    with_about_battery: bool = False,
    with_jack_resume: bool = False,
    with_hw_tone: bool = False,
    with_artist_chrono: bool = False,
    with_display_opts: bool = False,
    with_compilations: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 live header-bar battery percentage."""
    hdir = PATCHES_DIR / "header_battery"
    defines: list[str] = []
    if with_compilations:
        defines.append("HEADER_BATTERY_NEXT_COMPILATIONS")
    if with_about_battery:
        defines.append("HEADER_BATTERY_NEXT_ABOUT_BATTERY")
    branch_hooks = [
        BranchHook(0x03BEB4, 0xE92D4038, "header_battery_select_hook", "b"),
        BranchHook(0x0DA800, 0xE92D40F8, "header_battery_update_all_hook", "b"),
        BranchHook(0x099D4C, 0xE92D4010, "header_battery_notify_entry_hook", "b"),
        BranchHook(0x099DB8, 0xEA00FBB2, "header_battery_notify_tail_hook", "b"),
        BranchHook(0x071710, 0xE3A07000, "header_battery_media_get_hook", "b"),
    ]
    if (
        not with_jack_resume
        and not with_hw_tone
        and not with_artist_chrono
        and not with_display_opts
    ):
        branch_hooks.extend([
            BranchHook(0x070A30, 0xE3A00000, "header_battery_settings_get_hook", "b"),
            BranchHook(0x0C5EA8, 0xE3A08000, "header_battery_settings_set_hook", "b"),
        ])
    cdir = PATCHES_DIR / "common"
    keep_syms = [
        "header_battery_select_hook",
        "header_battery_update_all_hook",
        "header_battery_update_all",
        "header_battery_notify_entry_hook",
        "header_battery_notify_tail_hook",
        "header_battery_media_get_hook",
        "header_battery_settings_get_hook",
        "header_battery_settings_set_hook",
        "header_battery_select",
        "header_battery_poll_gate",
        "header_battery_is_enabled",
        "header_battery_format",
        "header_battery_set",
        "g_batt_state",
        "batt_adc_q4_to_pct",
        "batt_pct_get_state",
        "batt_pct_poll_sample",
        "batt_pct_get_current",
    ]
    if with_about_battery:
        keep_syms.extend(["header_battery_about_show_row", "header_battery_sync_about"])
    return FeatureSpec(
        name="header_battery",
        c_sources=(cdir / "battery_pct.c", hdir / "header_battery.c"),
        asm_sources=(hdir / "header_battery_hooks.S",),
        include_dirs=(cdir,),
        defines=tuple(defines),
        keep_symbols=tuple(keep_syms),
        branch_hooks=tuple(branch_hooks),
        resource_mutator=lambda comp, _ab=with_about_battery: mutate_header_battery_resources(
            comp, with_about_battery=_ab
        ),
    )


def build_jack_resume_feature(
    with_header_battery: bool = False,
    with_hw_tone: bool = False,
    with_artist_chrono: bool = False,
    with_display_opts: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for 3-state Headphone Jack Mode & auto-resume."""
    jdir = PATCHES_DIR / "jack_resume"
    defines: list[str] = []
    if with_header_battery:
        defines.append("JACK_RESUME_NEXT_HEADER_BATTERY")
    branch_hooks = [
        BranchHook(0x07AA6C, 0xE92D4010, "jack_resume_jack_hook", "b"),
        BranchHook(0x0A2E00, 0xE92D40F8, "jack_resume_toggle_pause_hook", "b"),
        BranchHook(0x0A2EC0, 0xE92D4FF0, "jack_resume_play_item_hook", "b"),
        BranchHook(0x0A410C, 0xE92D4038, "jack_resume_stop_hook", "b"),
        BranchHook(0x14FD94, 0xEBFEDAB1, "jack_resume_monitor_hook", "b"),
        BranchHook(0x14FDE0, 0xEBFD279F, "jack_resume_post_hook", "bl"),
        BranchHook(0x07D0D4, 0xEBFF0672, "jack_resume_reconcile_hook", "bl"),
    ]
    if (
        not with_hw_tone
        and not with_artist_chrono
        and not with_display_opts
    ):
        branch_hooks.extend([
            BranchHook(0x070A30, 0xE3A00000, "jack_resume_settings_get_hook", "b"),
            BranchHook(0x0C5EA8, 0xE3A08000, "jack_resume_settings_set_hook", "b"),
        ])
    return FeatureSpec(
        name="jack_resume",
        c_sources=(jdir / "jack_resume.c",),
        asm_sources=(jdir / "jack_resume_hooks.S",),
        defines=tuple(defines),
        keep_symbols=(
            "jack_resume_jack_hook",
            "jack_resume_toggle_pause_hook",
            "jack_resume_play_item_hook",
            "jack_resume_stop_hook",
            "jack_resume_monitor_hook",
            "jack_resume_post_hook",
            "jack_resume_reconcile_hook",
            "jack_resume_settings_get_hook",
            "jack_resume_settings_set_hook",
            "jack_resume_debounce",
            "jack_resume_post_sensor",
            "jack_resume_on_jack",
            "jack_resume_reconcile",
            "jack_resume_set",
            "g_jack_paused",
        ),
        branch_hooks=tuple(branch_hooks),
        resource_mutator=mutate_jack_resume_resources,
    )


def build_hw_tone_feature(
    with_jack_resume: bool = False,
    with_header_battery: bool = False,
    with_artist_chrono: bool = False,
    with_display_opts: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for PP5022 COP Shelving Biquad EQ & zero-clipping Tone Control."""
    hdir = PATCHES_DIR / "hw_tone"
    defines: list[str] = []
    if with_jack_resume:
        defines.append("HW_TONE_NEXT_JACK_RESUME")
    elif with_header_battery:
        defines.append("HW_TONE_NEXT_HEADER_BATTERY")
    branch_hooks = [
        BranchHook(0x151424, 0xEBFB3E19, "hw_tone_pcm_hook", "bl"),
        BranchHook(0x14E8B8, 0xE92D4070, "hw_tone_output_stop_hook", "b"),
        BranchHook(0x13B504, 0xE59F1010, "hw_tone_reset_outptrs_hook", "b"),
    ]
    if not with_display_opts:
        branch_hooks.extend([
            BranchHook(0x0AF228, 0xE8BD8070, "hw_tone_prefs_load_hook", "b"),
            BranchHook(0x088CCC, 0xE8BD8038, "hw_tone_prefs_reset_hook", "b"),
        ])
    if not with_artist_chrono and not with_display_opts:
        branch_hooks.extend([
            BranchHook(0x070A30, 0xE3A00000, "hw_tone_settings_get_hook", "b"),
            BranchHook(0x0C5EA8, 0xE3A08000, "hw_tone_settings_set_hook", "b"),
        ])
    return FeatureSpec(
        name="hw_tone",
        c_sources=(hdir / "hw_tone.c",),
        asm_sources=(hdir / "hw_tone_hooks.S", hdir / "hw_tone_dsp.S"),
        defines=tuple(defines),
        keep_symbols=(
            "hw_tone_pcm_hook",
            "hw_tone_output_stop_hook",
            "hw_tone_reset_outptrs_hook",
            "hw_tone_prefs_load_hook",
            "hw_tone_prefs_reset_hook",
            "hw_tone_settings_get_hook",
            "hw_tone_settings_set_hook",
            "hw_tone_sync_prefs",
            "hw_tone_process_pcm",
            "hw_tone_get",
            "hw_tone_set",
            "hw_tone_biquad_ch",
            "hw_tone_biquad_mono",
            "hw_tone_shelf1_ch",
            "hw_tone_adaptive_ch",
            "hw_tone_adaptive_mono",
            "g_tone_bank",
            "g_tone_cfg",
            "g_tone_reset_seq",
            "g_tone_state",
        ),
        branch_hooks=tuple(branch_hooks),
        insn_edits=(
            InsnEdit(0x049C14, 0xE5D018E8, "mov r1, #0"),
            InsnEdit(0x0A3C4C, 0xE2010001, "mov r0, #0"),
            InsnEdit(0x0A3C58, 0xE00000A1, "mov r0, #0"),
            InsnEdit(0x0A3CBC, 0xE92D41F0, "b 0x000A3C34"),
        ),
        resource_mutator=mutate_hw_tone_resources,
    )


def build_artist_chrono_feature(
    with_letters_scroll: bool = False,
    with_hw_tone: bool = False,
    with_jack_resume: bool = False,
    with_header_battery: bool = False,
    with_display_opts: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 chronological Artist albums & All-songs ordering."""
    adir = PATCHES_DIR / "artist_chrono"
    defines: list[str] = []
    if with_letters_scroll:
        defines.append("ARTIST_CHRONO_WITH_LETTERS_SCROLL")
    if with_hw_tone:
        defines.append("ARTIST_CHRONO_NEXT_HW_TONE")
    elif with_jack_resume:
        defines.append("ARTIST_CHRONO_NEXT_JACK_RESUME")
    elif with_header_battery:
        defines.append("ARTIST_CHRONO_NEXT_HEADER_BATTERY")

    branch_hooks = [
        BranchHook(0x048F58, 0xEB023C84, "artist_chrono_album_index_hook", "bl"),
        BranchHook(0x04A7DC, 0xEB023663, "artist_chrono_songs_index_hook", "bl"),
        BranchHook(0x047980, 0xE92D4FFF, "artist_chrono_copy_matching_hook", "b"),
        BranchHook(0x0463F8, 0xE92D4FF8, "artist_chrono_copy_nth_hook", "b"),
    ]
    if not with_display_opts:
        branch_hooks.extend([
            BranchHook(0x070A30, 0xE3A00000, "artist_chrono_settings_get_hook", "b"),
            BranchHook(0x0C5EA8, 0xE3A08000, "artist_chrono_settings_set_hook", "b"),
        ])
    keep_syms = [
        "artist_chrono_album_index_hook",
        "artist_chrono_songs_index_hook",
        "artist_chrono_copy_matching_hook",
        "artist_chrono_copy_nth_hook",
        "artist_chrono_settings_get_hook",
        "artist_chrono_settings_set_hook",
        "artist_chrono_sort_album_index",
        "artist_chrono_sort_songs_index",
        "artist_chrono_copy_matching",
        "artist_chrono_copy_nth",
        "artist_chrono_is_all_songs",
        "artist_chrono_nth_song",
        "artist_chrono_set",
    ]
    if with_letters_scroll:
        branch_hooks.append(BranchHook(0x0824F0, 0xE3550000, "artist_chrono_wheel_hook", "b"))
        keep_syms.extend(["artist_chrono_wheel_hook", "artist_chrono_should_bypass_letters"])

    return FeatureSpec(
        name="artist_chrono",
        c_sources=(adir / "artist_chrono.c",),
        asm_sources=(adir / "artist_chrono_hooks.S",),
        defines=tuple(defines),
        keep_symbols=tuple(keep_syms),
        branch_hooks=tuple(branch_hooks),
        resource_mutator=mutate_artist_chrono_resources,
    )


def build_browse_backstack_feature(with_search: bool = False) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 single-detour browse backstack restore."""
    bdir = PATCHES_DIR / "browse_backstack"
    return FeatureSpec(
        name="browse_backstack",
        c_sources=(bdir / "browse_backstack.c",),
        asm_sources=(bdir / "browse_backstack_hooks.S",),
        defines=("BB_WITH_SEARCH",) if with_search else (),
        keep_symbols=(
            "bb_pop_pre_trampoline",
            "bb_pop_post_trampoline",
            "bb_query_clear_all_trampoline",
            "bb_same_view_trampoline",
            "browse_backstack_is_active",
            "bb_capture_before_browse",
            "bb_discard_snap",
            "bb_unwind_to_detour_base",
            "bb_reset_dest_list",
            "bb_reset_all",
            "bb_on_pop_pre",
            "bb_on_pop_post",
            "g_browse_snap",
            "g_bb_pending",
        ),
        branch_hooks=(
            BranchHook(0x0A4F10, 0xE5940104, "bb_pop_pre_trampoline", "bl"),
            BranchHook(0x0A4F7C, 0xE1A01006, "bb_pop_post_trampoline", "bl"),
            BranchHook(0x0CC988, 0xE92D40F8, "bb_query_clear_all_trampoline", "b"),
            BranchHook(0x0D59B0, 0xE1A06000, "bb_same_view_trampoline", "b"),
        ),
        resource_mutator=mutate_browse_backstack_resources,
    )


def build_up_next_feature(with_gapless: bool = False, with_search: bool = False) -> FeatureSpec:
    """Return the modular FeatureSpec for 1.4.1 Live Playing Queue viewer & queue editor."""
    udir = PATCHES_DIR / "up_next"
    defines: list[str] = []
    if with_gapless:
        defines.append("UP_NEXT_WITH_GAPLESS")
    rel_vtable_edits: list[RelVtableEdit] = []
    if not with_search:  # search owns the renderer ui_event slot and chains to up_next_ui_event
        defines.append("UP_NEXT_OWN_UI_EVENT")
        rel_vtable_edits.append(RelVtableEdit(0x0257D0, 0x0257AC, 0x000571A8, "up_next_ui_event"))
    return FeatureSpec(
        name="up_next",
        c_sources=(udir / "up_next.c",),
        asm_sources=(udir / "up_next_hooks.S",),
        defines=tuple(defines),
        keep_symbols=(
            "up_next_get_prop_hook",
            "up_next_get_indexed_prop_hook",
            "up_next_ui_refresh_hook",
            "up_next_tick_hook",
            "up_next_do_sleep_hook",
            "up_next_get_prop",
            "up_next_get_indexed_prop",
            "up_next_on_track_changed",
            "up_next_on_progress_tick",
            "up_next_on_playback_active",
            "up_next_on_sleep",
            "up_next_ui_event",
            "up_next_dispatch",
            "g_up_next",
        ),
        branch_hooks=(
            BranchHook(0x070FA8, 0xE92D43F0, "up_next_get_prop_hook", "b"),
            BranchHook(0x06C350, 0xE92D41F0, "up_next_get_indexed_prop_hook", "b"),
            BranchHook(0x0D96CC, 0xE1A00004, "up_next_ui_refresh_hook", "b"),
            BranchHook(0x0CAAE0, 0xE92D4038, "up_next_tick_hook", "b"),
            BranchHook(0x0CA444, 0xE92D4010, "up_next_do_sleep_hook", "b"),
        ),
        rel_vtable_edits=tuple(rel_vtable_edits),
        resource_mutator=mutate_up_next_resources,
    )


def build_search_feature(
    with_gapless: bool = False,
    with_play_next: bool = False,
    with_browse_backstack: bool = False,
    with_up_next: bool = False,
    with_display_opts: bool = False,
    with_artist_chrono: bool = False,
    with_hw_tone: bool = False,
    with_jack_resume: bool = False,
    with_header_battery: bool = False,
) -> FeatureSpec:
    """Return the modular FeatureSpec for Music -> Search (upstream v1.3.1)."""
    sdir = PATCHES_DIR / "search"
    defines: list[str] = []
    if with_gapless:
        defines.append("SEARCH_WITH_GAPLESS")
    if with_play_next:
        defines.append("SEARCH_WITH_PLAY_NEXT")
    if with_browse_backstack:
        defines.append("SEARCH_WITH_BROWSE_BACKSTACK")
    if with_up_next:
        defines.append("SEARCH_NEXT_UI_UP_NEXT")
    for cname, enabled in (
        ("DISPLAY_OPTS", with_display_opts),
        ("ARTIST_CHRONO", with_artist_chrono),
        ("HW_TONE", with_hw_tone),
        ("JACK_RESUME", with_jack_resume),
        ("HEADER_BATTERY", with_header_battery),
    ):
        if enabled:
            defines.append(f"SEARCH_NEXT_SETTINGS_{cname}")
            break
    keep_syms = [
        "search_settings_get_hook",
        "search_settings_set_hook",
        "search_home_mask_hook",
        "search_bmpview_paint_hook",
        "search_dispatch",
        "search_ui_event",
        "search_vm_action",
        "search_run_query",
        "search_utf16_to_safe_utf8",
        "search_paint",
        "search_on_disk_mode",
        "search_udiv",
        "g_search",
    ]
    branch_hooks = [
        BranchHook(0x070A30, 0xE3A00000, "search_settings_get_hook", "b"),
        BranchHook(0x0C5EA8, 0xE3A08000, "search_settings_set_hook", "b"),
        BranchHook(0x08C678, 0xEB002D46, "search_dispatch", "bl"),
        BranchHook(0x068840, 0xEA000043, "search_home_mask_hook", "b"),
    ]
    if not with_browse_backstack:
        keep_syms.append("search_unmount_hook")
        branch_hooks.append(BranchHook(0x0CC988, 0xE92D40F8, "search_unmount_hook", "b"))
    return FeatureSpec(
        name="search",
        c_sources=(sdir / "search.c",),
        asm_sources=(sdir / "search_hooks.S",),
        defines=tuple(defines),
        keep_symbols=tuple(keep_syms),
        branch_hooks=tuple(branch_hooks),
        rel_vtable_edits=(
            RelVtableEdit(0x0212C4, 0x021260, 0x00037354, "search_bmpview_paint_hook"),
            RelVtableEdit(0x0257D0, 0x0257AC, 0x000571A8, "search_ui_event"),
        ),
        resource_mutator=mutate_search_resources,
    )


def build_display_opts_feature(
    with_album_view: bool = False,
    with_menu_scroll: bool = False,
    with_artist_chrono: bool = False,
    with_hw_tone: bool = False,
    with_jack_resume: bool = False,
    with_header_battery: bool = False,
    with_compilations: bool = False,
    with_search: bool = False,
) -> FeatureSpec:
    """Return the internal FeatureSpec for Display Options (Now Playing 3/2-Line & 5-speed Text Speed)."""
    ddir = PATCHES_DIR / "display_opts"
    defines: list[str] = []
    if with_compilations:
        defines.append("DISPLAY_OPTS_WITH_COMPILATIONS")
    if with_album_view:
        defines.append("DISPLAY_OPTS_WITH_ALBUM_VIEW")
    if with_menu_scroll:
        defines.append("DISPLAY_OPTS_WITH_MENU_SCROLL")
    for cname, enabled in (
        ("HW_TONE", with_hw_tone),
    ):
        if enabled:
            defines.append(f"DISPLAY_OPTS_NEXT_PREFS_{cname}")
            break
    for cname, enabled in (
        ("ARTIST_CHRONO", with_artist_chrono),
        ("HW_TONE", with_hw_tone),
        ("JACK_RESUME", with_jack_resume),
        ("HEADER_BATTERY", with_header_battery),
    ):
        if enabled:
            defines.append(f"DISPLAY_OPTS_NEXT_{cname}")
            break

    keep_syms = [
        "display_opts_prefs_load_hook",
        "display_opts_prefs_reset_hook",
        "display_opts_settings_get_hook",
        "display_opts_settings_set_hook",
        "display_opts_sync_prefs",
        "display_opts_reset_prefs",
        "display_opts_get",
        "display_opts_set",
        "g_display_opts",
    ]
    branch_hooks = [
        BranchHook(0x0AF228, 0xE8BD8070, "display_opts_prefs_load_hook", "b"),
        BranchHook(0x088CCC, 0xE8BD8038, "display_opts_prefs_reset_hook", "b"),
    ]
    if not with_search:  # search owns these two sites and chains to display_opts
        branch_hooks.extend([
            BranchHook(0x070A30, 0xE3A00000, "display_opts_settings_get_hook", "b"),
            BranchHook(0x0C5EA8, 0xE3A08000, "display_opts_settings_set_hook", "b"),
        ])
    if with_album_view:
        keep_syms.extend(["np_layout_init_hook", "np_layout_reload_hook", "np_layout_apply", "display_opts_on_view_ready"])
        branch_hooks.extend([
            BranchHook(0x0492D8, 0xE5940018, "np_layout_init_hook", "b"),
            BranchHook(0x0DC3D4, 0xE92D4010, "np_layout_reload_hook", "b"),
        ])
    if with_menu_scroll:
        keep_syms.extend(["menu_scroll_draw_hook", "menu_scroll_sched_hook", "display_opts_sched_menu"])
        branch_hooks.extend([
            BranchHook(0x05948C, 0xE92D43F0, "menu_scroll_draw_hook", "b"),
            BranchHook(0x0CB914, 0xE1A00005, "menu_scroll_sched_hook", "b"),
        ])
    return FeatureSpec(
        name="display_opts",
        c_sources=(ddir / "display_opts.c",),
        asm_sources=(ddir / "display_opts_hooks.S",),
        defines=tuple(defines),
        keep_symbols=tuple(keep_syms),
        branch_hooks=tuple(branch_hooks),
        resource_mutator=mutate_display_opts_resources,
    )


FEATURE_REGISTRY = {
    "album_view": build_album_view_feature,
    "gapless": build_gapless_feature,
    "menu_scroll": build_menu_scroll_feature,
    "artists_comp": build_artists_comp_feature,
    "playlist_actions": build_playlist_actions_feature,
    "hold_menu": build_hold_menu_feature,
    "perf_fixes": build_perf_fixes_feature,
    "np_actions": build_np_actions_feature,
    "letters_scroll": build_letters_scroll_feature,
    "scroll_hotpaths": build_scroll_hotpaths_feature,
    "lcd_serialization": build_lcd_serialization_feature,
    "about_battery": build_about_battery_feature,
    "play_next": build_play_next_feature,
    "queue_actions": build_queue_actions_feature,
    "browse_actions": build_browse_actions_feature,
    "header_battery": build_header_battery_feature,
    "jack_resume": build_jack_resume_feature,
    "hw_tone": build_hw_tone_feature,
    "artist_chrono": build_artist_chrono_feature,
    "browse_backstack": build_browse_backstack_feature,
    "up_next": build_up_next_feature,
    "search": build_search_feature,
}


def run_cmd(cmd: list[str]) -> None:
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(
            f"Command failed ({res.returncode}): {' '.join(cmd)}\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )


def assemble_at(
    asm_source: str | None,
    vma: int,
    tmp_dir: Path,
    tag: str,
    syms: dict[str, int] | None = None,
    file_path: Path | None = None,
) -> bytes:
    """Assemble ARMv4T assembly at exact VMA using arm-none-eabi-as/ld/objcopy."""
    src = file_path if file_path is not None else (tmp_dir / f"{tag}.s")
    if file_path is None:
        assert asm_source is not None
        src.write_text(asm_source, encoding="utf-8")
    obj = tmp_dir / f"{tag}.o"
    elf = tmp_dir / f"{tag}.elf"
    raw = tmp_dir / f"{tag}.bin"

    run_cmd([
        "arm-none-eabi-as",
        "-march=armv4t",
        "-mcpu=arm7tdmi",
        str(src),
        "-o",
        str(obj),
    ])

    ld_cmd = [
        "arm-none-eabi-ld",
        "-Ttext",
        f"0x{vma:x}",
        str(obj),
        "-o",
        str(elf),
    ]
    if syms:
        for k, val in sorted(syms.items()):
            ld_cmd.extend(["--defsym", f"{k}=0x{val:x}"])
    run_cmd(ld_cmd)

    run_cmd([
        "arm-none-eabi-objcopy",
        "-O",
        "binary",
        "-j",
        ".text",
        str(elf),
        str(raw),
    ])
    return raw.read_bytes()


def compile_and_link_features(
    features: list[FeatureSpec],
    out_elf: Path,
    tmp_dir: Path,
    target: TargetConfig | None = None,
) -> tuple[bytes, int, dict[str, int], dict[str, int]]:
    """Compile all selected feature sources and link into a single ARMv4T ELF."""
    tgt = target if target is not None else TARGETS["mini2g"]
    objects: list[Path] = []
    keep_syms: list[str] = []

    for feat in features:
        inc_flags = [f"-I{d}" for d in feat.include_dirs]
        def_flags = [f"-D{tgt.cpp_define}", *(f"-D{d}" for d in feat.defines)]
        for idx, src in enumerate(feat.c_sources + feat.asm_sources):
            obj = tmp_dir / f"{feat.name}_{idx}_{src.stem}.o"
            lang_flags = ["-x", "assembler-with-cpp"] if src.suffix.lower() == ".s" else []
            cmd = [
                "arm-none-eabi-gcc",
                *CFLAGS_COMMON,
                *lang_flags,
                *inc_flags,
                *def_flags,
                "-c",
                str(src),
                "-o",
                str(obj),
            ]
            run_cmd(cmd)
            objects.append(obj)
        keep_syms.extend(feat.keep_symbols)

    if not objects:
        if out_elf.exists():
            out_elf.unlink()
        return b"", 0, {}, {"text": 0, "rodata": 0, "text_rodata": 0, "bss": 0, "elf_bytes": 0}

    rendered_ld = tmp_dir / "linker.ld"
    run_cmd([
        "arm-none-eabi-gcc",
        "-E",
        "-P",
        "-x",
        "c",
        f"-I{PATCHES_DIR}",
        f"-D{tgt.cpp_define}",
        str(PATCHES_DIR / "linker.ld"),
        "-o",
        str(rendered_ld),
    ])

    ld_cmd = [
        "arm-none-eabi-ld",
        "-T",
        str(rendered_ld),
        "-e",
        keep_syms[0],
        *[arg for s in keep_syms for arg in ("-u", s)],
        "-o",
        str(out_elf),
        *(str(o) for o in objects),
    ]
    run_cmd(ld_cmd)

    raw_elf = out_elf.read_bytes()
    with out_elf.open("rb") as f:
        elf = ELFFile(f)
        if elf["e_machine"] != "EM_ARM":
            raise ValueError(f"Unexpected ELF machine: {elf['e_machine']}")
        text_sec = elf.get_section_by_name(".text")
        bss_sec = elf.get_section_by_name(".bss")
        data_sec = elf.get_section_by_name(".data")
        if text_sec is None or bss_sec is None:
            raise ValueError("Missing .text or .bss section in linked ELF")
        if text_sec["sh_addr"] != tgt.text_base:
            raise ValueError(f"Unexpected .text addr 0x{text_sec['sh_addr']:x}")
        if bss_sec["sh_addr"] != tgt.bss_base or bss_sec["sh_type"] != "SHT_NOBITS":
            raise ValueError(f"Unexpected .bss addr/type 0x{bss_sec['sh_addr']:x}")
        if data_sec is not None and data_sec["sh_size"] != 0:
            raise ValueError("Non-empty .data section is unsupported")
        if text_sec["sh_size"] % 4 or bss_sec["sh_size"] % 4:
            raise ValueError("Unaligned .text or .bss size")

        payload = text_sec.data()
        bss_size = int(bss_sec["sh_size"])
        symtab = elf.get_section_by_name(".symtab")
        symbols: dict[str, int] = {}
        for sym in symtab.iter_symbols():
            if sym["st_shndx"] != "SHN_UNDEF" and sym.name:
                stype = sym["st_info"]["type"]
                sbind = sym["st_info"]["bind"]
                if stype == "STT_FUNC" and (sym["st_value"] & 1):
                    raise ValueError(f"Thumb function symbol unsupported on ARMv4T: {sym.name}")
                if sbind == "STB_GLOBAL" and stype in ("STT_FUNC", "STT_OBJECT", "STT_NOTYPE"):
                    symbols[sym.name] = int(sym["st_value"])

    feat_names = {f.name for f in features}
    expected_bss = (
        (21132 if "gapless" in feat_names else 0)
        + (4 if "lcd_serialization" in feat_names else 0)
        + (4 if "play_next" in feat_names else 0)
        + (8 if ("about_battery" in feat_names or "header_battery" in feat_names) else 0)
        + (4 if "jack_resume" in feat_names else 0)
        + (136 if "hw_tone" in feat_names else 0)
        + (2712 if "browse_backstack" in feat_names else 0)
        + (152 if "up_next" in feat_names else 0)
        + (976 if "search" in feat_names else 0)
        + (4 if ("album_view" in feat_names or "menu_scroll" in feat_names) else 0)
    )
    if bss_size != expected_bss:
        raise ValueError(f"Unexpected .bss size {bss_size}B (expected {expected_bss}B)")
    if tgt.bss_base + bss_size >= tgt.bss_heap_guard:
        raise ValueError(
            f"SDRAM .bss end 0x{tgt.bss_base + bss_size:08X} reaches or exceeds heap floor 0x{tgt.bss_heap_guard:08X}"
        )

    text_end_sym = symbols.get("__enhanced_text_end", tgt.text_base + len(payload))
    text_only_bytes = text_end_sym - tgt.text_base
    rodata_bytes = len(payload) - text_only_bytes
    if text_only_bytes < 0 or rodata_bytes < 0:
        raise ValueError(f"Invalid __enhanced_text_end 0x{text_end_sym:X} for payload len {len(payload)}")

    sec_sizes = {
        "text": text_only_bytes,
        "rodata": rodata_bytes,
        "text_rodata": len(payload),
        "bss": bss_size,
        "elf_bytes": len(raw_elf),
    }
    return payload, bss_size, symbols, sec_sizes


def check_album_view_non_collision(
    offset: int, length: int, target: TargetConfig | None = None
) -> None:
    tgt = target if target is not None else TARGETS["mini2g"]
    end = offset + length
    for s, e in tgt.album_view_spans:
        if offset < e and end > s:
            raise ValueError(
                f"Patch range 0x{offset:06X}..0x{end:06X} collides with Album View span 0x{s:06X}..0x{e:06X}"
            )


def normalize_to_stock_osos(
    raw_osos: bytes, target: TargetConfig | None = None
) -> tuple[bytes, str]:
    """Validate 1.4.1 OSOS input and normalize legacy clean_album inputs back to stock 1.4.1."""
    tgt = target if target is not None else _infer_target_from_osos(raw_osos)
    if len(raw_osos) != tgt.orig_osos_len or raw_osos[-4:] != END_MARKER:
        raise ValueError(
            f"Unexpected input OSOS length/end marker (len=0x{len(raw_osos):X}, tail={raw_osos[-4:].hex()})"
        )
    digest = hashlib.sha256(raw_osos).hexdigest()
    if digest == tgt.stock_osos_sha256:
        return raw_osos, "stock_141"
    if tgt.clean_album_osos_sha256 is not None and digest == tgt.clean_album_osos_sha256:
        buf = bytearray(raw_osos)
        data_base = tgt.pixo_root + word(raw_osos, tgt.pixo_root + 4)
        if data_base != tgt.pixo_data_base:
            raise ValueError(f"Unexpected Pixo data_base 0x{data_base:X}")
        view_entries: dict[int, tuple[int, int]] = {}
        for i in range(word(raw_osos, tgt.pixo_root + 8)):
            hdr = tgt.pixo_root + 12 + 16 * i
            if raw_osos[hdr : hdr + 4][::-1] == b"View":
                cnt = word(raw_osos, hdr + 4)
                tbl = tgt.pixo_root + word(raw_osos, hdr + 12)
                for key, rel_off, size in struct.iter_unpack("<III", raw_osos[tbl : tbl + 12 * cnt]):
                    view_entries[key] = (tgt.pixo_data_base + rel_off, size)
                break
        if not view_entries:
            raise ValueError("Missing View directory while normalizing clean_album OSOS")

        def _get_v(vid: int) -> bytes:
            off, sz = view_entries[vid]
            return bytes(buf[off : off + sz])

        def _put_v(vid: int, blob: bytes) -> None:
            off, sz = view_entries[vid]
            if len(blob) != sz:
                raise ValueError(f"Size mismatch normalizing View 0x{vid:04X}")
            buf[off : off + sz] = blob

        apply_album_view_to_views(_get_v, _put_v, revert=True)
        norm = bytes(buf)
        if hashlib.sha256(norm).hexdigest() != tgt.stock_osos_sha256:
            raise ValueError("Normalized OSOS SHA-256 mismatch against canonical stock 1.4.1")
        return norm, "clean_album_normalized"
    raise ValueError(
        f"Unsupported input OSOS SHA-256 {digest}; expected stock {tgt.name} 1.4.1 "
        f"({tgt.stock_osos_sha256})"
    )


def apply_album_view_to_osos(
    stock_osos: bytes, target: TargetConfig | None = None
) -> bytes:
    """Derive canonical clean_album OSOS in memory directly from stock 1.4.1 OSOS."""
    tgt = target if target is not None else _infer_target_from_osos(stock_osos)
    if len(stock_osos) != tgt.orig_osos_len or hashlib.sha256(stock_osos).hexdigest() != tgt.stock_osos_sha256:
        raise ValueError(f"apply_album_view_to_osos requires canonical stock {tgt.name} 1.4.1 OSOS")
    composer = PixoResourceComposer(stock_osos, target=tgt)
    mutate_album_view_resources(composer)
    out = bytearray(stock_osos)
    composer.emit(out)
    res = bytes(out)
    if tgt.clean_album_osos_sha256 is not None and hashlib.sha256(res).hexdigest() != tgt.clean_album_osos_sha256:
        raise ValueError("Derived album_osos SHA-256 mismatch against expected clean_album OSOS")
    return res


def compose_resources(
    stock_osos: bytes,
    features: list[FeatureSpec],
    target: TargetConfig | None = None,
) -> PixoResourceComposer:
    """Validate canonical stock OSOS and execute Pixo resource mutators in stage order."""
    tgt = target if target is not None else _infer_target_from_osos(stock_osos)
    if len(stock_osos) != tgt.orig_osos_len or stock_osos[-4:] != END_MARKER:
        raise ValueError(f"Unexpected stock {tgt.name} 1.4.1 OSOS length or end marker")
    if hashlib.sha256(stock_osos).hexdigest() != tgt.stock_osos_sha256:
        raise ValueError(f"Input OSOS SHA-256 mismatch against canonical stock {tgt.name} 1.4.1 OSOS")

    composer = PixoResourceComposer(stock_osos, target=tgt)
    composer.meta["enabled_features"] = {f.name for f in features}
    feat_by_name = {f.name: f for f in features}
    for stage_name in CANONICAL_RESOURCE_STAGE_ORDER:
        feat = feat_by_name.get(stage_name)
        if feat is not None and feat.resource_mutator is not None:
            feat.resource_mutator(composer)
    for feat in features:
        if feat.name not in CANONICAL_RESOURCE_STAGE_ORDER and feat.resource_mutator is not None:
            feat.resource_mutator(composer)

    if "comp_open" in composer.meta:
        mutate_lite_menus(composer)

    if "album_view" in feat_by_name:
        _apply_hw34_atom_1867_fix(composer)

    validate_tcmd_profile(stock_osos, composer.get("TCmd", 0x2380), target=tgt)
    return composer


def apply_features(
    stock_osos: bytes,
    features: list[FeatureSpec],
    payload: bytes,
    bss_size: int,
    symbols: dict[str, int],
    composer: PixoResourceComposer,
    tmp_dir: Path,
    target: TargetConfig | None = None,
) -> tuple[bytearray, dict, int]:
    """Extend OSOS, emit composed resources, verify original words, and apply assembled patches."""
    tgt = target if target is not None else composer.target
    extended = bytearray(stock_osos[: tgt.text_base]) + payload

    resource_log = composer.emit(extended)
    resource_tail_bytes = int(resource_log["resource_tail_bytes"])

    extended.extend(END_MARKER)
    if len(extended) > tgt.text_limit or len(extended) % 4 != 0:
        raise ValueError(
            f"Extended OSOS 0x{len(extended):X} exceeds 0x{tgt.text_limit:X} or is unaligned"
        )

    # Update the 5 startup/scatter words
    startup_updates = {
        0x0000E8: len(extended),
        0x0002E8: 0x04000000 + len(extended) - 4,
        0x0004A8: 0x04000000 + len(extended) - 4,
        tgt.scatter_bss_off: 0x000C8104 + bss_size,
        0x0004B0: tgt.bss_base + bss_size,
    }
    for off, exp, desc in tgt.startup_patches:
        actual = word(extended, off)
        if actual != exp:
            raise ValueError(
                f"Unexpected startup/scatter word at 0x{off:06X} ({desc}): "
                f"got 0x{actual:08X}, expected 0x{exp:08X}"
            )
        struct.pack_into("<I", extended, off, startup_updates[off])

    all_defsyms: dict[str, int] = dict(symbols)
    for feat in features:
        all_defsyms.update(feat.defsyms)

    applied_log: dict[str, object] = {
        "branch_hooks": [],
        "overlay_jumps": [],
        "inline_blocks": [],
        "insn_edits": [],
        "ptr_edits": [],
        "rel_vtable_edits": [],
        "resources": resource_log,
    }

    seen_patch_sites: dict[int, str] = {}
    for feat in features:
        for site_off, desc in (
            *((h.offset, f"branch_hook:{h.symbol}") for h in feat.branch_hooks),
            *((ov.offset, f"overlay_jump:{ov.symbol}") for ov in feat.overlay_jumps),
            *((e.offset, f"insn_edit:{e.asm_line}") for e in feat.insn_edits),
            *((p.offset, f"ptr_edit:{p.symbol}") for p in feat.ptr_edits),
            *((rv.offset, f"rel_vtable:{rv.symbol}") for rv in feat.rel_vtable_edits),
        ):
            if site_off in seen_patch_sites:
                raise ValueError(
                    f"Duplicate patch site 0x{site_off:06X}: {seen_patch_sites[site_off]} vs {desc}"
                )
            seen_patch_sites[site_off] = desc

    for feat in features:
        for idx, blk in enumerate(feat.inline_blocks):
            check_album_view_non_collision(blk.offset, len(blk.expected_words) * 4, target=tgt)
            for w_i, exp in enumerate(blk.expected_words):
                at = blk.offset + w_i * 4
                got = word(extended, at)
                if got != exp:
                    raise ValueError(
                        f"Inline block mismatch at 0x{at:06X}: got 0x{got:08X}, expected 0x{exp:08X}"
                    )
            blob = assemble_at(
                None,
                blk.offset,
                tmp_dir,
                f"{feat.name}_inline_{idx}",
                syms=all_defsyms,
                file_path=blk.asm_path,
            )
            if len(blob) != len(blk.expected_words) * 4:
                raise ValueError(
                    f"Inline block {blk.asm_path.name} assembled to {len(blob)}B, "
                    f"expected {len(blk.expected_words) * 4}B"
                )
            extended[blk.offset : blk.offset + len(blob)] = blob
            applied_log["inline_blocks"].append({
                "offset": f"0x{blk.offset:06X}",
                "length": len(blob),
                "source": str(blk.asm_path.relative_to(ROOT)),
            })

        for idx, edit in enumerate(feat.insn_edits):
            check_album_view_non_collision(edit.offset, 4, target=tgt)
            got = word(extended, edit.offset)
            if got != edit.expected:
                raise ValueError(
                    f"Instruction edit mismatch at 0x{edit.offset:06X}: "
                    f"got 0x{got:08X}, expected 0x{edit.expected:08X}"
                )
            asm_src = f".syntax unified\n.arch armv4t\n.arm\n.text\n    {edit.asm_line}\n"
            blob = assemble_at(asm_src, edit.offset, tmp_dir, f"{feat.name}_edit_{idx}")
            if len(blob) != 4:
                raise ValueError(f"Expected 4B edit at 0x{edit.offset:06X}, got {len(blob)}B")
            extended[edit.offset : edit.offset + 4] = blob
            applied_log["insn_edits"].append({
                "offset": f"0x{edit.offset:06X}",
                "asm": edit.asm_line,
                "word": f"0x{struct.unpack('<I', blob)[0]:08X}",
            })

        for idx, hook in enumerate(feat.branch_hooks):
            check_album_view_non_collision(hook.offset, 4, target=tgt)
            got = word(extended, hook.offset)
            if got != hook.expected:
                raise ValueError(
                    f"Branch hook mismatch at 0x{hook.offset:06X} ({hook.symbol}): "
                    f"got 0x{got:08X}, expected 0x{hook.expected:08X}"
                )
            target_addr = symbols[hook.symbol]
            asm_src = (
                f".syntax unified\n.arch armv4t\n.arm\n.text\n"
                f"    {hook.mnemonic} {hook.symbol}\n"
            )
            blob = assemble_at(
                asm_src,
                hook.offset,
                tmp_dir,
                f"{feat.name}_hook_{idx}",
                syms={hook.symbol: target_addr},
            )
            if len(blob) != 4:
                raise ValueError(f"Expected 4B branch at 0x{hook.offset:06X}, got {len(blob)}B")
            encoded_word = struct.unpack("<I", blob)[0]
            expected_top_byte = {
                "b": 0xEA,
                "bl": 0xEB,
                "beq": 0x0A,
                "bne": 0x1A,
                "bhi": 0x8A,
                "bleq": 0x0B,
                "blne": 0x1B,
            }
            if (
                hook.mnemonic in expected_top_byte
                and (encoded_word >> 24) != expected_top_byte[hook.mnemonic]
            ):
                raise ValueError(
                    f"Unexpected ARM opcode for {hook.mnemonic} at 0x{hook.offset:06X}: 0x{encoded_word:08X}"
                )
            extended[hook.offset : hook.offset + 4] = blob
            applied_log["branch_hooks"].append({
                "offset": f"0x{hook.offset:06X}",
                "mnemonic": hook.mnemonic,
                "symbol": hook.symbol,
                "target": f"0x{target_addr:08X}",
                "word": f"0x{encoded_word:08X}",
            })

        for idx, ov in enumerate(feat.overlay_jumps):
            check_album_view_non_collision(ov.offset, 8, target=tgt)
            got0 = word(extended, ov.offset)
            got1 = word(extended, ov.offset + 4)
            if got0 != ov.expected_w0 or got1 != ov.expected_w1:
                raise ValueError(
                    f"Overlay jump mismatch at 0x{ov.offset:06X} ({ov.symbol}): "
                    f"got (0x{got0:08X}, 0x{got1:08X}), expected (0x{ov.expected_w0:08X}, 0x{ov.expected_w1:08X})"
                )
            target_addr = symbols[ov.symbol]
            asm_src = (
                f".syntax unified\n.arch armv4t\n.arm\n.text\n"
                f"    ldr pc, [pc, #-4]\n"
                f"    .word {ov.symbol}\n"
            )
            blob = assemble_at(
                asm_src,
                ov.offset,
                tmp_dir,
                f"{feat.name}_ov_{idx}",
                syms={ov.symbol: target_addr},
            )
            if len(blob) != 8:
                raise ValueError(f"Expected 8B overlay jump at 0x{ov.offset:06X}")
            extended[ov.offset : ov.offset + 8] = blob
            applied_log["overlay_jumps"].append({
                "offset": f"0x{ov.offset:06X}",
                "symbol": ov.symbol,
                "target": f"0x{target_addr:08X}",
            })

        for ptr in feat.ptr_edits:
            check_album_view_non_collision(ptr.offset, 4, target=tgt)
            got = word(extended, ptr.offset)
            if got != ptr.expected:
                raise ValueError(
                    f"Pointer edit mismatch at 0x{ptr.offset:06X} ({ptr.symbol}): "
                    f"got 0x{got:08X}, expected 0x{ptr.expected:08X}"
                )
            target_addr = symbols[ptr.symbol]
            in_text = tgt.text_base <= target_addr < tgt.text_base + len(payload)
            in_bss = tgt.bss_base <= target_addr < tgt.bss_base + bss_size
            if target_addr % 4 != 0 or not (in_text or in_bss):
                raise ValueError(f"Invalid ARM pointer target 0x{target_addr:08X} for {ptr.symbol}")
            struct.pack_into("<I", extended, ptr.offset, target_addr)
            applied_log["ptr_edits"].append({
                "offset": f"0x{ptr.offset:06X}",
                "symbol": ptr.symbol,
                "expected": f"0x{ptr.expected:08X}",
                "target": f"0x{target_addr:08X}",
            })

        for rv in feat.rel_vtable_edits:
            check_album_view_non_collision(rv.offset, 4, target=tgt)
            got = word(extended, rv.offset)
            if got != rv.expected:
                raise ValueError(
                    f"RelVtableEdit mismatch at 0x{rv.offset:06X} ({rv.symbol}): "
                    f"got 0x{got:08X}, expected 0x{rv.expected:08X}"
                )
            target_addr = symbols[rv.symbol]
            if target_addr % 4 != 0 or not (tgt.text_base <= target_addr < tgt.text_base + len(payload)):
                raise ValueError(f"Invalid ARM vtable target 0x{target_addr:08X} for {rv.symbol}")
            rel = (target_addr - rv.vtable_base) & 0xFFFFFFFF
            struct.pack_into("<I", extended, rv.offset, rel)
            applied_log["rel_vtable_edits"].append({
                "offset": f"0x{rv.offset:06X}",
                "vtable_base": f"0x{rv.vtable_base:08X}",
                "symbol": rv.symbol,
                "expected": f"0x{rv.expected:08X}",
                "rel": f"0x{rel:08X}",
                "target": f"0x{target_addr:08X}",
            })

    return extended, applied_log, resource_tail_bytes


@dataclass
class AtaEntry:
    slot: int
    magic: bytes
    tag: bytes
    entry_id: int
    dev_offset: int
    file_offset: int
    length: int
    addr: int
    entry_pt: int
    chksum: int
    vers: int
    load_addr: int

    def tag_str(self) -> str:
        return self.tag[::-1].decode("ascii", errors="replace")

    def to_dict(self, new_dev_offset: int | None = None, new_length: int | None = None, new_chksum: int | None = None) -> dict:
        dev = self.dev_offset if new_dev_offset is None else new_dev_offset
        ln = self.length if new_length is None else new_length
        chk = self.chksum if new_chksum is None else new_chksum
        return {
            "slot": self.slot,
            "tag": self.tag_str(),
            "raw_tag": self.tag.decode("ascii", errors="replace"),
            "id": self.entry_id,
            "dev_offset": f"0x{dev:06X}",
            "file_offset": f"0x{dev + SECTOR:06X}",
            "len": ln,
            "checksum": f"0x{chk:08X}",
            "vers": f"0x{self.vers:X}",
        }


def align512(n: int) -> int:
    return ((n + SECTOR - 1) // SECTOR) * SECTOR


def _rel_or_abs(path: Path) -> str:
    try:
        return str(path.resolve().relative_to(ROOT))
    except ValueError:
        return str(path)


def load_ata_image_bytes(path: Path) -> tuple[bytes, dict | None]:
    """Load raw !ATA image bytes, transparently extracting Firmware-* from .ipsw ZIP archives."""
    raw = path.read_bytes()
    if raw[:4] != b"PK\x03\x04":
        return raw, None

    with zipfile.ZipFile(io.BytesIO(raw), "r") as zf:
        infos = zf.infolist()
        fw_infos = [
            info for info in infos if not info.is_dir() and Path(info.filename).name.startswith("Firmware-")
        ]
        if len(fw_infos) != 1:
            raise ValueError(
                f"Expected exactly 1 Firmware-* member in {path}, found {[i.filename for i in fw_infos]}"
            )
        fw_info = fw_infos[0]
        ata_bytes = zf.read(fw_info.filename)
        members = []
        for info in infos:
            members.append({
                "filename": info.filename,
                "is_dir": info.is_dir(),
                "compress_type": info.compress_type,
                "date_time": info.date_time,
                "external_attr": info.external_attr,
                "create_system": info.create_system,
                "data": None if (info.is_dir() or info.filename == fw_info.filename) else zf.read(info.filename),
            })
    return ata_bytes, {"firmware_member": fw_info.filename, "members": members}


def write_ata_image_bytes(
    path: Path,
    ata_bytes: bytes,
    ipsw_meta: dict | None,
    default_firmware_member: str = "Firmware-7.1.4.1",
) -> bytes:
    """Write raw !ATA bytes or repack an .ipsw ZIP archive when path ends with .ipsw."""
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.suffix.lower() != ".ipsw":
        path.write_bytes(ata_bytes)
        return ata_bytes

    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as zf:
        if ipsw_meta is not None:
            fw_name = ipsw_meta["firmware_member"]
            for m in ipsw_meta["members"]:
                zi = zipfile.ZipInfo(filename=m["filename"], date_time=m["date_time"])
                zi.compress_type = m["compress_type"]
                zi.external_attr = m["external_attr"]
                zi.create_system = m["create_system"]
                if m["is_dir"]:
                    zf.writestr(zi, b"")
                elif m["filename"] == fw_name:
                    zf.writestr(zi, ata_bytes, compress_type=m["compress_type"])
                else:
                    zf.writestr(zi, m["data"], compress_type=m["compress_type"])
        else:
            zi = zipfile.ZipInfo(filename=default_firmware_member, date_time=(2005, 2, 23, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zf.writestr(zi, ata_bytes, compress_type=zipfile.ZIP_DEFLATED)
    out_zip = buf.getvalue()
    path.write_bytes(out_zip)
    return out_zip


def parse_ata_container(
    raw: bytes,
    target: TargetConfig | None = None,
    *,
    allow_patched: bool = False,
) -> dict:
    """Parse and validate any Apple v3 !ATA firmware container (MacPod, WinPod, raw, compact)."""
    min_osos = target.orig_osos_len if target is not None else min(t.orig_osos_len for t in TARGETS.values())
    if len(raw) < OSOS_FILE_OFFSET + min_osos:
        raise ValueError(f"Input image too small ({len(raw)} B) for 1.4.1 OSOS")
    if raw[HEADER_MAGIC_OFFSET : HEADER_MAGIC_OFFSET + 4] != b"]ih[":
        raise ValueError(f"Missing Apple [hi] magic at 0x{HEADER_MAGIC_OFFSET:X}")
    dir_off_raw, hdr_sz, fmt_ver = struct.unpack_from("<IHH", raw, HEADER_DIR_INFO_OFFSET)
    if dir_off_raw != 0x4000 or fmt_ver != 3:
        raise ValueError(
            f"Unsupported Apple firmware directory header: dir_off=0x{dir_off_raw:X}, "
            f"hdr_sz=0x{hdr_sz:X}, fmt_ver={fmt_ver}"
        )
    vol_base = SECTOR
    dir_base = dir_off_raw + vol_base

    entries: list[AtaEntry] = []
    for slot in range(DIR_SLOTS):
        rec_off = dir_base + slot * DIR_RECORD_SIZE
        magic, tag, eid, dev_off, length, addr, entry_pt, chksum, vers, load_addr = struct.unpack_from(
            "<4s4sIIIIIIII", raw, rec_off
        )
        if magic == b"!ATA":
            file_off = dev_off + vol_base
            if dev_off % SECTOR != 0 or length == 0 or file_off + length > len(raw):
                raise ValueError(
                    f"Out-of-bounds/unaligned !ATA slot {slot} ({tag!r}): "
                    f"dev=0x{dev_off:X}, len=0x{length:X}, img_len=0x{len(raw):X}"
                )
            entries.append(
                AtaEntry(
                    slot=slot,
                    magic=magic,
                    tag=tag,
                    entry_id=eid,
                    dev_offset=dev_off,
                    file_offset=file_off,
                    length=length,
                    addr=addr,
                    entry_pt=entry_pt,
                    chksum=chksum,
                    vers=vers,
                    load_addr=load_addr,
                )
            )
        elif magic != b"\x00\x00\x00\x00":
            raise ValueError(f"Unexpected non-!ATA magic {magic!r} at slot {slot} (0x{rec_off:X})")

    osos_entries = [e for e in entries if e.tag in (b"soso", b"osos")]
    if len(osos_entries) != 1:
        raise ValueError(f"Expected 1 soso/osos entry, found {len(osos_entries)}")
    osos = osos_entries[0]

    dpua_entries = [e for e in entries if e.tag in (b"dpua", b"aupd")]
    if len(dpua_entries) > 1:
        raise ValueError(f"Expected at most 1 dpua/aupd entry, found {len(dpua_entries)}")

    tgt = target
    if tgt is None:
        for cand in TARGETS.values():
            if osos.length == cand.orig_osos_len:
                tgt = cand
                break
        if tgt is None and allow_patched and dpua_entries:
            de = dpua_entries[0]
            d_sha = hashlib.sha256(raw[de.file_offset : de.file_offset + de.length]).hexdigest()
            for cand in TARGETS.values():
                if any(d_sha == v_sha for _, _, v_sha, _, _ in cand.dpua_variants):
                    tgt = cand
                    break
        if tgt is None:
            raise ValueError(
                f"Unexpected stock OSOS geometry: dev=0x{osos.dev_offset:X}, "
                f"file=0x{osos.file_offset:X}, len=0x{osos.length:X}"
            )

    if osos.dev_offset != 0x4400 or osos.file_offset != OSOS_FILE_OFFSET:
        raise ValueError(
            f"Unexpected {tgt.name} OSOS geometry: dev=0x{osos.dev_offset:X}, "
            f"file=0x{osos.file_offset:X}, len=0x{osos.length:X}"
        )
    if not allow_patched and osos.length != tgt.orig_osos_len:
        raise ValueError(
            f"Unexpected stock {tgt.name} OSOS geometry: dev=0x{osos.dev_offset:X}, "
            f"file=0x{osos.file_offset:X}, len=0x{osos.length:X} (expected 0x{tgt.orig_osos_len:X})"
        )
    if allow_patched and not (tgt.orig_osos_len <= osos.length <= tgt.text_limit):
        raise ValueError(
            f"Patched {tgt.name} OSOS length 0x{osos.length:X} out of bounds "
            f"[0x{tgt.orig_osos_len:X}, 0x{tgt.text_limit:X}]"
        )

    osos_slice = raw[osos.file_offset : osos.file_offset + osos.length]
    osos_calc = sum(osos_slice) & 0xFFFFFFFF
    if osos_calc != osos.chksum:
        raise ValueError(
            f"Input OSOS checksum mismatch: stored=0x{osos.chksum:08X}, calc=0x{osos_calc:08X}"
        )
    if osos.length == tgt.orig_osos_len:
        stock_osos, input_osos_variant = normalize_to_stock_osos(osos_slice, target=tgt)
    else:
        if len(osos_slice) % 4 != 0 or osos_slice[-4:] != END_MARKER:
            raise ValueError("Patched OSOS unaligned or missing 55AA55AA end marker")
        stock_osos, input_osos_variant = b"", "patched"

    if not dpua_entries:
        dpua_entry = None
        dpua_variant = "absent"
        dpua_sha256 = None
        dpua_stored_chk = None
    else:
        dpua_entry = dpua_entries[0]
        dpua_bytes = raw[dpua_entry.file_offset : dpua_entry.file_offset + dpua_entry.length]
        dpua_sum = sum(dpua_bytes) & 0xFFFFFFFF
        dpua_sha256 = hashlib.sha256(dpua_bytes).hexdigest()
        dpua_stored_chk = dpua_entry.chksum
        dpua_variant = None
        for v_name, v_len, v_sha, v_sum, v_chk in tgt.dpua_variants:
            if (
                dpua_entry.length == v_len
                and dpua_sha256 == v_sha
                and dpua_sum == v_sum
                and dpua_stored_chk == v_chk
            ):
                dpua_variant = v_name
                break
        if dpua_variant is None:
            raise ValueError(
                f"Unrecognized or corrupted {tgt.name} dpua payload (len=0x{dpua_entry.length:X}, "
                f"sha={dpua_sha256[:16]}..., sum=0x{dpua_sum:08X}, chk=0x{dpua_stored_chk:08X})"
            )

    if len(raw) == MACPOD_32M_SIZE:
        kind = "macpod_32m"
    elif len(raw) == WINPOD_39M_SIZE:
        kind = "winpod_39m"
    elif len(raw) >= FIXED_PARTITION_MIN_SIZE and len(raw) % SECTOR == 0:
        kind = "partition_raw"
    else:
        kind = "compact_ata"

    return {
        "target": tgt.name,
        "orig_osos_len": tgt.orig_osos_len,
        "kind": kind,
        "input_size": len(raw),
        "vol_base": vol_base,
        "dir_base": dir_base,
        "fmt_ver": fmt_ver,
        "entries": entries,
        "osos_entry": osos,
        "dpua_entry": dpua_entry,
        "stock_osos": stock_osos,
        "input_osos_variant": input_osos_variant,
        "dpua_variant": dpua_variant,
        "dpua_sha256": dpua_sha256,
        "dpua_stored_chk": dpua_stored_chk,
    }


def repack_ata_container(
    base_raw: bytes,
    parsed: dict,
    extended_osos: bytes,
    target: TargetConfig | None = None,
) -> tuple[bytearray, dict]:
    """Repack extended OSOS into any !ATA container with collision-driven shifting and hibe removal."""
    tgt = target if target is not None else TARGETS[parsed.get("target", "mini2g")]
    if len(extended_osos) < tgt.orig_osos_len or len(extended_osos) > tgt.text_limit:
        raise ValueError(f"Extended OSOS size 0x{len(extended_osos):X} out of valid bounds")
    if len(extended_osos) % 4 != 0 or extended_osos[-4:] != END_MARKER:
        raise ValueError("Extended OSOS unaligned or missing 55AA55AA end marker")

    kind = parsed["kind"]
    vol_base = int(parsed["vol_base"])
    dir_base = int(parsed["dir_base"])
    entries: list[AtaEntry] = parsed["entries"]
    osos: AtaEntry = parsed["osos_entry"]

    orig_osos_end = osos.file_offset + tgt.orig_osos_len
    orig_osos_end_aligned = align512(orig_osos_end)
    extra = len(extended_osos) - tgt.orig_osos_len
    new_osos_end = osos.file_offset + len(extended_osos)
    new_osos_end_aligned = align512(new_osos_end)

    dropped_hibe = [e for e in entries if e is not osos and e.tag in (b"ebih", b"hibe")]
    kept_after = sorted(
        (e for e in entries if e is not osos and e.tag not in (b"ebih", b"hibe")),
        key=lambda e: e.dev_offset,
    )

    prev_limit = orig_osos_end_aligned
    for e in kept_after:
        if e.dev_offset < orig_osos_end_aligned:
            raise ValueError(
                f"Entry {e.tag_str()} at dev=0x{e.dev_offset:X} sits below OSOS end 0x{orig_osos_end_aligned:X}"
            )
        if e.dev_offset < prev_limit:
            raise ValueError(
                f"Overlapping !ATA entry {e.tag_str()} at dev=0x{e.dev_offset:X} < 0x{prev_limit:X}"
            )
        prev_limit = align512(e.file_offset + e.length)

    cursor = new_osos_end_aligned
    plan: list[tuple[AtaEntry, int]] = []
    for idx, e in enumerate(kept_after):
        if idx == 0 and extra > 0 and e.dev_offset == orig_osos_end_aligned:
            new_dev = orig_osos_end_aligned + align512(extra)
        elif e.dev_offset < cursor:
            new_dev = cursor
        else:
            new_dev = e.dev_offset
        plan.append((e, new_dev))
        cursor = align512(new_dev + vol_base + e.length)

    needed_end = cursor
    if kind == "compact_ata":
        out_size = align512(max(len(base_raw), needed_end))
        out = bytearray(base_raw)
        if out_size > len(out):
            out.extend(bytes(out_size - len(out)))
    else:
        if needed_end > len(base_raw):
            raise ValueError(
                f"Fixed {kind} partition overflow: needed 0x{needed_end:X} > size 0x{len(base_raw):X}"
            )
        out = bytearray(base_raw)

    # Move kept entries in descending dev_offset order so overlapping shifts never clobber sources
    for idx in range(len(plan) - 1, -1, -1):
        e, new_dev = plan[idx]
        if new_dev == e.dev_offset:
            continue
        delta = new_dev - e.dev_offset
        src_end = (
            min(len(base_raw), align512(e.file_offset + e.length))
            if kind == "compact_ata"
            else (e.file_offset + e.length)
        )
        if idx == 0 and extra > 0 and e.dev_offset == orig_osos_end_aligned:
            src_start = orig_osos_end
            out[src_start + delta : src_end + delta] = base_raw[src_start:src_end]
        else:
            src_start = e.dev_offset
            out[new_dev : new_dev + (src_end - src_start)] = base_raw[src_start:src_end]

    # Write extended OSOS and zero alignment slack ONLY when OSOS expanded
    out[osos.file_offset : new_osos_end] = extended_osos
    if extra > 0:
        if plan and plan[0][0].dev_offset == orig_osos_end_aligned:
            base_shift = plan[0][1] - plan[0][0].dev_offset
            out[new_osos_end : orig_osos_end + base_shift] = bytes(base_shift - extra)
        else:
            out[new_osos_end : new_osos_end_aligned] = bytes(new_osos_end_aligned - new_osos_end)

    # Rewrite !ATA directory contiguously from slot 0 (hole-free)
    new_osos_chk = sum(extended_osos) & 0xFFFFFFFF
    final_records: list[tuple[AtaEntry, int, int, int]] = [
        (osos, osos.dev_offset, len(extended_osos), new_osos_chk),
        *((e, new_dev, e.length, e.chksum) for e, new_dev in plan),
    ]
    max_orig_slot = max(e.slot for e in entries)
    for slot_idx, (e, dev_off, ln, chk) in enumerate(final_records):
        struct.pack_into(
            "<4s4sIIIIIIII",
            out,
            dir_base + slot_idx * DIR_RECORD_SIZE,
            e.magic,
            e.tag,
            e.entry_id,
            dev_off,
            ln,
            e.addr,
            e.entry_pt,
            chk,
            e.vers,
            e.load_addr,
        )
    for slot_idx in range(len(final_records), max_orig_slot + 1):
        rec_off = dir_base + slot_idx * DIR_RECORD_SIZE
        out[rec_off : rec_off + DIR_RECORD_SIZE] = EMPTY_DIR_SLOT

    dpua_shift = 0
    new_dpua_dev = None
    new_dpua_file = None
    for e, new_dev in plan:
        if e.tag in (b"dpua", b"aupd"):
            dpua_shift = new_dev - e.dev_offset
            new_dpua_dev = new_dev
            new_dpua_file = new_dev + vol_base
            break

    container_entries = []
    for slot_idx, (e, dev_off, ln, chk) in enumerate(final_records):
        d = e.to_dict(new_dev_offset=dev_off, new_length=ln, new_chksum=chk)
        d["slot"] = slot_idx
        d["shifted_bytes"] = dev_off - e.dev_offset
        container_entries.append(d)

    invalidated = [
        {**e.to_dict(), "reason": "hibernate_incompatible_with_patched_osos"}
        for e in dropped_hibe
    ]

    return out, {
        "osos_checksum": new_osos_chk,
        "dpua_shift_bytes": dpua_shift,
        "new_dpua_dev_offset": new_dpua_dev,
        "new_dpua_file_offset": new_dpua_file,
        "entries": container_entries,
        "invalidated_entries": invalidated,
        "output_size": len(out),
    }


def repack_mdfw(base_mdfw: bytes, extended_osos: bytes) -> tuple[bytearray, int, int]:
    """Compatibility wrapper over parse_ata_container + repack_ata_container."""
    parsed = parse_ata_container(base_mdfw)
    out, info = repack_ata_container(base_mdfw, parsed, extended_osos)
    return out, int(info["dpua_shift_bytes"]), int(info["osos_checksum"])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--target",
        choices=tuple(TARGETS.keys()),
        default="mini2g",
        help="Target iPod hardware profile (default: mini2g)",
    )
    parser.add_argument(
        "--features",
        default=DEFAULT_FEATURES,
        help=f"Comma-separated list of features to enable (default: {DEFAULT_FEATURES})",
    )
    parser.add_argument(
        "--input",
        type=Path,
        default=None,
        help="Input Apple !ATA partition dump (MacPod 32MiB, WinPod 39MiB, compact !ATA), .ipsw archive, or raw stock OSOS",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=None,
        help="Output full !ATA partition image (for ipodpatcher -r/-w) or .ipsw archive",
    )
    parser.add_argument(
        "--osos-output",
        type=Path,
        default=None,
        help="Standalone raw OSOS binary output (for ipodpatcher -wb / emulator, distinct from 8B-header .ipod)",
    )
    parser.add_argument("--elf", type=Path, default=None)
    parser.add_argument("--manifest", type=Path, default=None)
    parser.add_argument("--report", type=Path, default=None)
    parser.add_argument("--skip-verify", action="store_true")
    args = parser.parse_args()

    target = TARGETS[args.target]
    input_path = args.input if args.input is not None else target.default_input
    output_path = args.output if args.output is not None else target.default_output
    osos_out = args.osos_output if args.osos_output is not None else target.default_osos_output
    elf_out = args.elf if args.elf is not None else target.default_elf
    manifest_out = args.manifest if args.manifest is not None else target.default_manifest
    report_out = args.report if args.report is not None else target.default_report

    feature_names = [f.strip() for f in args.features.split(",") if f.strip()]
    if len(set(feature_names)) != len(feature_names):
        raise ValueError(f"Duplicate feature(s) in --features: {feature_names}")
    unknown = [f for f in feature_names if f not in FEATURE_REGISTRY]
    if unknown:
        raise ValueError(f"Unknown feature(s): {unknown}. Available: {sorted(FEATURE_REGISTRY)}")
    feature_set = set(feature_names)
    for name in feature_names:
        for dep in FEATURE_DEPENDENCIES.get(name, ()):
            if dep not in feature_set:
                raise ValueError(f"Feature {name!r} requires dependency {dep!r}")
    has_display_opts = ("album_view" in feature_set or "menu_scroll" in feature_set)

    def instantiate_feature(name: str) -> FeatureSpec:
        if name == "gapless":
            return build_gapless_feature(
                with_letters=("letters_scroll" in feature_set),
            )
        if name == "artists_comp":
            return build_artists_comp_feature()
        if name == "np_actions":
            return build_np_actions_feature(
                with_browse_backstack=("browse_backstack" in feature_set),
                with_compilations=("artists_comp" in feature_set),
            )
        if name == "about_battery":
            return build_about_battery_feature(
                with_header_battery=("header_battery" in feature_set),
            )
        if name == "header_battery":
            return build_header_battery_feature(
                with_about_battery=("about_battery" in feature_set),
                with_jack_resume=("jack_resume" in feature_set),
                with_hw_tone=("hw_tone" in feature_set),
                with_artist_chrono=("artist_chrono" in feature_set),
                with_display_opts=has_display_opts,
                with_compilations=("artists_comp" in feature_set),
            )
        if name == "jack_resume":
            return build_jack_resume_feature(
                with_header_battery=("header_battery" in feature_set),
                with_hw_tone=("hw_tone" in feature_set),
                with_artist_chrono=("artist_chrono" in feature_set),
                with_display_opts=has_display_opts,
            )
        if name == "hw_tone":
            return build_hw_tone_feature(
                with_jack_resume=("jack_resume" in feature_set),
                with_header_battery=("header_battery" in feature_set),
                with_artist_chrono=("artist_chrono" in feature_set),
                with_display_opts=has_display_opts,
            )
        if name == "artist_chrono":
            return build_artist_chrono_feature(
                with_letters_scroll=("letters_scroll" in feature_set),
                with_hw_tone=("hw_tone" in feature_set),
                with_jack_resume=("jack_resume" in feature_set),
                with_header_battery=("header_battery" in feature_set),
                with_display_opts=has_display_opts,
            )
        if name == "letters_scroll":
            return build_letters_scroll_feature(
                with_hotpaths=("scroll_hotpaths" in feature_set),
                with_artist_chrono=("artist_chrono" in feature_set),
            )
        if name == "play_next":
            return build_play_next_feature(
                with_gapless=("gapless" in feature_set),
                with_queue_actions=("queue_actions" in feature_set),
                with_browse_actions=("browse_actions" in feature_set),
                with_artist_chrono=("artist_chrono" in feature_set),
                with_browse_backstack=("browse_backstack" in feature_set),
                with_up_next=("up_next" in feature_set),
                with_playlist_actions=("playlist_actions" in feature_set),
            )
        if name == "up_next":
            return build_up_next_feature(
                with_gapless=("gapless" in feature_set),
                with_search=("search" in feature_set),
            )
        if name == "browse_backstack":
            return build_browse_backstack_feature(with_search=("search" in feature_set))
        if name == "search":
            if not has_display_opts:
                raise ValueError("search needs album_view or menu_scroll (it chains to display_opts)")
            return build_search_feature(
                with_gapless=("gapless" in feature_set),
                with_play_next=("play_next" in feature_set),
                with_browse_backstack=("browse_backstack" in feature_set),
                with_up_next=("up_next" in feature_set),
                with_display_opts=has_display_opts,
            )
        return FEATURE_REGISTRY[name]()

    features = [instantiate_feature(name) for name in feature_names]
    if has_display_opts:
        features.append(
            build_display_opts_feature(
                with_album_view=("album_view" in feature_set),
                with_menu_scroll=("menu_scroll" in feature_set),
                with_artist_chrono=("artist_chrono" in feature_set),
                with_hw_tone=("hw_tone" in feature_set),
                with_jack_resume=("jack_resume" in feature_set),
                with_header_battery=("header_battery" in feature_set),
                with_compilations=("artists_comp" in feature_set),
                with_search=("search" in feature_set),
            )
        )

    base_ata, ipsw_meta = load_ata_image_bytes(input_path)
    is_raw_osos = (
        ipsw_meta is None
        and len(base_ata) == target.orig_osos_len
        and base_ata[HEADER_MAGIC_OFFSET : HEADER_MAGIC_OFFSET + 4] != b"]ih["
    )
    if is_raw_osos:
        stock_osos, input_osos_variant = normalize_to_stock_osos(base_ata, target=target)
        parsed = None
    else:
        parsed = parse_ata_container(base_ata, target=target)
        stock_osos = parsed["stock_osos"]
        input_osos_variant = parsed["input_osos_variant"]

    composer = compose_resources(stock_osos, features, target=target)
    for feat in features:
        if feat.name == "search":  # search.c draws / takes wheel events by script atom number
            feat.defines = feat.defines + (f"SRCH_OPEN_ATOM={composer.meta['srch_atoms'][0]}",)

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    elf_out.parent.mkdir(parents=True, exist_ok=True)
    osos_out.parent.mkdir(parents=True, exist_ok=True)
    manifest_out.parent.mkdir(parents=True, exist_ok=True)

    with TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        payload, bss_size, symbols, sec_sizes = compile_and_link_features(
            features, elf_out, tmp_dir, target=target
        )
        extended_osos_ba, applied_log, resource_tail_bytes = apply_features(
            stock_osos, features, payload, bss_size, symbols, composer, tmp_dir, target=target
        )
    extended_osos = bytes(extended_osos_ba)

    sec_sizes["resource_tail"] = resource_tail_bytes
    osos_out.write_bytes(extended_osos)

    if parsed is not None:
        out_ata_ba, repack_info = repack_ata_container(base_ata, parsed, extended_osos, target=target)
        out_ata = bytes(out_ata_ba)
        shift = int(repack_info["dpua_shift_bytes"])
        osos_chk = int(repack_info["osos_checksum"])
        written_out_bytes = write_ata_image_bytes(
            output_path, out_ata, ipsw_meta, default_firmware_member=target.default_ipsw_member
        )
        new_dpua_dev = repack_info["new_dpua_dev_offset"]
        new_dpua_file = repack_info["new_dpua_file_offset"]
        output_field = _rel_or_abs(output_path)
        output_mdfw_sha256 = hashlib.sha256(written_out_bytes).hexdigest()
        container_dict = {
            "kind": parsed["kind"],
            "input_is_ipsw": ipsw_meta is not None,
            "output_is_ipsw": output_path.suffix.lower() == ".ipsw",
            "ipsw_firmware_member": ipsw_meta["firmware_member"] if ipsw_meta is not None else None,
            "input_size": parsed["input_size"],
            "output_size": repack_info["output_size"],
            "output_ata_sha256": hashlib.sha256(out_ata).hexdigest(),
            "dir_base": f"0x{parsed['dir_base']:04X}",
            "vol_base": f"0x{parsed['vol_base']:03X}",
            "fmt_ver": parsed["fmt_ver"],
            "entries": repack_info["entries"],
            "invalidated_entries": repack_info["invalidated_entries"],
        }
        dpua_variant = parsed["dpua_variant"]
        dpua_sha256 = parsed["dpua_sha256"]
        dpua_stored_chk_str = (
            f"0x{parsed['dpua_stored_chk']:08X}" if parsed["dpua_stored_chk"] is not None else None
        )
    else:
        shift = 0
        osos_chk = sum(extended_osos) & 0xFFFFFFFF
        new_dpua_dev = None
        new_dpua_file = None
        output_field = None
        output_mdfw_sha256 = None
        container_dict = {
            "kind": "raw_osos",
            "input_is_ipsw": False,
            "output_is_ipsw": False,
            "ipsw_firmware_member": None,
            "input_size": len(base_ata),
            "output_size": len(extended_osos),
            "output_ata_sha256": None,
            "dir_base": None,
            "vol_base": None,
            "fmt_ver": None,
            "entries": [],
            "invalidated_entries": [],
        }
        dpua_variant = "absent"
        dpua_sha256 = None
        dpua_stored_chk_str = None

    total_headroom = target.text_limit - target.text_base - 4
    remaining_headroom = target.text_limit - len(extended_osos)
    manifest = {
        "target": target.name,
        "hw_ver": target.hw_ver,
        "iram_end": f"0x{target.iram_end:08X}",
        "features": feature_names,
        "input": _rel_or_abs(input_path),
        "output": output_field,
        "elf": _rel_or_abs(elf_out),
        "osos_bin": _rel_or_abs(osos_out),
        "text_base": f"0x{target.text_base:08X}",
        "text_limit": f"0x{target.text_limit:08X}",
        "bss_base": f"0x{target.bss_base:08X}",
        "sections": sec_sizes,
        "orig_osos_len": target.orig_osos_len,
        "new_osos_len": len(extended_osos),
        "added_osos_bytes": len(extended_osos) - target.orig_osos_len,
        "total_tail_budget_bytes": total_headroom,
        "remaining_tail_bytes": remaining_headroom,
        "osos_checksum": f"0x{osos_chk:08X}",
        "output_osos_sha256": hashlib.sha256(extended_osos).hexdigest(),
        "stock_osos_sha256": hashlib.sha256(stock_osos).hexdigest(),
        "input_osos_variant": input_osos_variant,
        "dpua_variant": dpua_variant,
        "dpua_sha256": dpua_sha256,
        "dpua_stored_checksum": dpua_stored_chk_str,
        "dpua_shift_bytes": shift,
        "new_dpua_dev_offset": f"0x{new_dpua_dev:06X}" if new_dpua_dev is not None else None,
        "new_dpua_file_offset": f"0x{new_dpua_file:06X}" if new_dpua_file is not None else None,
        "output_mdfw_sha256": output_mdfw_sha256,
        "container": container_dict,
        "applied": applied_log,
    }
    manifest_out.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    out_desc = f"{output_path} + {osos_out}" if parsed is not None else f"{osos_out}"
    print(
        f"Built [{target.name}] {out_desc} "
        f"(container={container_dict['kind']}, features={len(feature_names)}, .text={sec_sizes['text']}B, "
        f".rodata={sec_sizes['rodata']}B, resource_tail={resource_tail_bytes}B, .bss={bss_size}B, "
        f"remaining_tail={remaining_headroom}B / {total_headroom}B, dpua_shift=0x{shift:X})"
    )

    if not args.skip_verify:
        if target.name == "mini2g":
            import verify_build_141

            verify_rc = verify_build_141.run_verification(
                mdfw_path=output_path,
                elf_path=elf_out,
                manifest_path=manifest_out,
                report_path=report_out,
            )
            if verify_rc != 0:
                return verify_rc

    return 0


if __name__ == "__main__":
    sys.exit(main())
