# Architecture & Reverse-Engineering Reference — Pixo OS 1.4.1 Plus

> [!IMPORTANT]
> This document comes from the [original project](https://github.com/Rosselman/ipod-mini-pixo-plus) and describes its full 40-feature build for both iPod mini generations. This lite fork builds 21 of those features for the 2nd Gen only, so sizes, hashes and the module tables below do not match it, and many modules listed are not in this tree.

Technical reference for firmware developers. End-user behavior is in the [User Manual](USER_MANUAL.md); build and flash steps are in the [README](../README.md).

> [!NOTE]
> Unless noted otherwise, standalone ROM/`osos` addresses in §1–§7 refer to Apple Pixo OS `1.4.1` on the **iPod mini 2G** (`hw_ver == 7`, `PP5022`); see **§3.1 Multi-Target Architecture (`mini2g` vs `mini1g`)** and `patches/enhanced_141/common/fw_addrs.h` (`#ifdef TARGET_MINI1G`) for **iPod mini 1G** (`hw_ver == 4`, `PP5020`) mappings. Per-module hook, resource-ID and `prefs` columns in §7 come from a static scan of `scripts/build_enhanced_141.py` and the module sources; the authoritative applied lists are `build/build_manifest.json` (`mini2g`) and `build/mini1g/build_manifest.json` (`mini1g`).

## 1. System & Hardware Overview

### 1.1 SoC — PortalPlayer PP5022
- Dual-core 80 MHz `ARM7TDMI` (`ARMv4T`): main CPU + COP. Patches are **ARM mode only**: no `BLX reg`, no Thumb interworking (the Pixo ROM has none). Toolchain flags: `-march=armv4t -mcpu=arm7tdmi -marm -Os -ffreestanding -nostdlib -fno-builtin -Werror`.
- **`MUL Rd == Rm` hazard:** on ARMv4T `MUL` with destination equal to the first source operand is unpredictable; patches avoid that register allocation.
- **ADS `__rt_udiv` (`0x00014DCC`) reversed arguments:** Apple's divider takes its operands in the opposite order from `libgcc`. Every patch avoids division entirely: builds are `-nostdlib` with **zero `*div*` symbols**, using shift-subtract loops or reciprocal multiplies. The verifier rejects `libgcc`, `__aeabi_*`, `SHN_UNDEF`, `BLX` and Thumb.

### 1.2 Audio codec — Wolfson WM8731L / WM8711LG
- The iPod 4G's `WM8975G` hardware EQ registers **do not exist** here, which is why `hw_tone` implements Bass/Treble as a software shelving filter on the COP (§6.1).
- Headphone gain is two independent 7-bit PGAs: `R2` (`LHPOUT`) and `R3` (`RHPOUT`), `-73..+6 dB` in 1 dB steps. Bit `0x080` is zero-cross (`LZCEN`/`RZCEN`); bit `0x100` is `LRHPBOTH`, which copies one write to both channels and would **clobber independent balance** — patches write `R2|0x080` / `R3|0x080` (`|0x180` only when both are equal).
- The sleep/wake I²C register cache is `shadow[0..9]` at `0x13C528`; patches that write the PGA update that shadow so wake does not restore stale values.
- The 30-pin Dock **Line Out** (`LOUT`/`ROUT`) is physically upstream of `R2`/`R3`, so PGA changes never affect it. `iem_audio` detects the headphone jack and bypasses digital stages for Line Out use.

### 1.3 PMU & display
- **PMU `Philips PCF50606`:** 10-bit `BATVOLT` ADC read by `batt_read_adc` (`0x10600C`) via `pmu_adc_read` (`0x14BA10`, channel 3; synchronous I²C + 25 µs wait). Apple's 15-point Li-Ion tables: `0x103902C2` (Mini 2G, `hw_ver == 7`) and `0x103902A4` (Mini 1G). GPIO-only (zero I²C) checks: external power `0x06F26C`, charge state `0x06F214`, Microdrive spinning `0x06B470`.
- **LCD:** `138 × 110`, 2-bit grayscale. Menu text uses `Espy Sans 10 Bold` (budget `<= 114 px`); small text `Pixo 6 Regular`; colour map `cmap 0x25E374`.

## 2. Firmware Containers & Universal `!ATA` / `.ipsw` Repacker

`scripts/build_enhanced_141.py` accepts and emits:

| Container | Size / form | Notes |
|---|---|---|
| `macpod_32m` | `33,554,432` B | Mac (HFS+) firmware partition (default input/output) |
| `winpod_39m` | `41,094,144` B (39.19 MiB) | Windows (FAT32) firmware partition |
| `partition_raw` | raw `!ATA` partition | |
| `compact_ata` | `!ATA` image auto-grown when needed | |
| `.ipsw` | ZIP with `Firmware-7.2.6.1` / `3.2.6.1` / `6.2.6.1` + `manifest.plist` | in/out supported; member name & plist preserved |
| raw `osos` | `--osos-output` | for `ipodpatcher -wb` |

- **Directory:** Apple `version 3` firmware directory at partition offset `0x4000`, volume-space prefix `+0x200` (`dir_base 0x4200`, `vol_base 0x200`). `osos` is slot 0 (`devOffset 0x4400`, file offset `0x4600`); `aupd` (`dpua`) slot 1. Never treat the 32 MiB image as flat code at `0x0`.
- **Repack pipeline:** `normalize_to_stock_osos` (derive the canonical stock `osos`, including undoing an Album View–patched input) → compose resources/payload → extend `osos` → remove `hibe` hole-free (WinPod) → shift `dpua`/`osbk` by collision-driven `0x200`-aligned amounts (`dpua` shift `+212,480` B / `+0x33E00` in the canonical build, new `devOffset 0x377200`, `fileOffset 0x377400`) → recompute `osos` 32-bit additive checksum (`0x12BACAC6`) in the directory.
- **`dpua`:** stored RC4-encrypted behind a 512-byte Apple `v3` pre-header; it is moved byte-for-byte (checksum `0x0C13D674` preserved) and the verifier decrypts it to check the ARM vector table. `0x3433FC` is preserved.
- Negative cases rejected: corrupt `osos`/`dpua` checksum, fixed-partition overflow.

### 2.1 Flashing

This fork has no `.ipepatch` files, browser patcher or prebuilt apps. `scripts/pixo_flasher.py` (macOS) reads the iPod's firmware partition (`Apple_MDFW`, 32 MiB on a Mac-formatted mini) with `dd`, keeps a backup under `build/ipod-backups/`, runs `scripts/build_enhanced_141.py` on that dump (`macpod_32m` container; stock `1.4.1` only), then unmounts, writes and reads back to compare. `--restore` writes a backup back.

## 3. OSOS Memory Map, Linker Contract & Payload Layout

Canonical 40-feature `v1.2.0` builds (`build/build_manifest.json` & `build/mini1g/build_manifest.json`):

| Item | Mini 2G (`mini2g`, `hw_ver == 7`) | Mini 1G (`mini1g`, `hw_ver == 4`) |
|---|---|---|
| SoC / IRAM | `PP5022`, `128 KiB` (`0x40000000..0x40020000`) | `PP5020`, `96 KiB` (`0x40000000..0x40018000`) |
| Stock `osos` length | `3,402,816` B (`0x33EC40`) | `3,402,984` B (`0x33ECE8`) |
| New `osos` length (`limit 0x390000`) | `3,615,164` B (`0x3729BC`, `csum 0x12BACAC6`) | `3,615,296` B (`0x372A40`, `csum 0x12BB22A0`) |
| `.text` / `.rodata` / `.data` | `88,040` B at `0x0033EC3C` / `7,472` B / `0` B | `88,004` B at `0x0033ECE4` / `7,472` B / `0` B |
| `.bss` (`BSS_BASE`) | `24,824` B at `0x1452E670..0x14534768` | `24,824` B at `0x1452E6A8..0x145347A0` |
| Relocated `weiV` resource tail | `116,836` B | `116,836` B |
| Added `osos` bytes / remaining tail | `212,348` B / `120,388` B (budget `332,736` B) | `212,312` B / `120,256` B (budget `332,568` B) |

Frozen canonical SHA-256 (`v1.2.0` builds — Mini 2G is functionally identical to `v1.1.0` aside from renaming `Settings -> Menu Scroll` to `Settings -> Text Speed`):

| Target | Artifact | SHA-256 |
|---|---|---|
| `mini2g` | `dist/pixo141plus-v1.2.0-mini2g.ipepatch` (`65,522` B) | `2bdaf359426e83a40348ef2ea25857d2c2eaae0ab1dae6cfa502624aa127d0a9` |
| `mini2g` | `build/mini2g_141_enhanced_mdfw.bin` (MacPod 32 MiB) | `f84736ab59219c1aa2ac6edc9972a059b2c9dd4f575fefe54f136c00d27ec0ae` |
| `mini2g` | `build/mini2g_141_enhanced_osos.bin` | `f176b1003a7c99b7f8499c54609ed53361a0e3f3a58c97abc8b1c6f61e698c2d` |
| `mini2g` | `build/enhanced_141.elf` | `2608c6a37b4d01f0d421d2046deb037c4912092056f4d9d9cc5dc58749482c9b` |
| `mini2g` | Stock `1.4.1` `osos` (input) | `346504450c5201a632cafa38312093fc04b402b4ca37c79d7ca4a4167bb8f34d` |
| `mini1g` | `dist/pixo141plus-v1.2.0-mini1g.ipepatch` (`65,589` B) | `868374f8e2ab428a3f0b11e55a138be76e22106c7969d727e743fc131f04c84d` |
| `mini1g` | `build/mini1g/mini1g_141_enhanced_fw.bin` (compact `!ATA`) | `8becfcf33b31e84f2123067c146ce4ca6cee5ce61d6b876884b6c6199c93e995` |
| `mini1g` | `build/mini1g/mini1g_141_enhanced_osos.bin` | `2b2f443fa3fc9f8e54980a8edd17f38486ded7ef951c35a9dbd4f37fe3fb055d` |
| `mini1g` | `build/mini1g/enhanced_141.elf` | `2940e62ef07d26feedb2a0f07b2aa958edd21aab3332beaec8a0a0ca626d5c62` |
| `mini1g` | Stock `1.4.1` `osos` (input) | `2f844307acf62702fc247b19a148f35d497ce59d6ef7790b242200b5d64b09df` |

- `osos` is loaded at SDRAM `0x10000000`; file offset ≈ address − `0x1007A754` in the scatter-loaded data region.
- **`.data == 0` invariant:** Apple's scatterload copies only its own region list; a patch `.data` section would never be initialised. All state is `.bss`, zeroed by patching the scatter BSS length (`STARTUP_PATCHES`: total length, boot end marker, memmap end marker, `0xC8104` bss-zero length at `0x207A8` [2G] / `0x20328` [1G], startup bss end `BSS_BASE`).
- `.bss` must end below the heap floor (`0x145365B0`); both canonical builds fit comfortably (`0x14534768` on 2G, `0x145347A0` on 1G with dynamic boot `heap_floor = 0x105364A0`).
- Linker script: `patches/enhanced_141/linker.ld` (preprocessed with `FW_TEXT_BASE` / `FW_BSS_BASE`).

### 3.1 Multi-Target Architecture (`mini2g` PP5022 vs `mini1g` PP5020)

- **Single-source address table (`patches/enhanced_141/common/fw_addrs.h`):** Driven by `-DTARGET_MINI1G` (omitted on `mini2g`), defining the 6 architectural constants (`FW_TEXT_BASE`, `FW_TEXT_LIMIT`, `FW_BSS_BASE`, `FW_IRAM_BASE`, `FW_IRAM_END`, `FW_RESET_OUTPTRS_IRAM_ADDR`) and `413` `FW_A_*` ROM/SDRAM/IRAM macros (derived from `extracted/mini1g_symbol_map.json` + 4 low-ROM helpers) across all `.c`, `.S`, and linker files.
- **`PP5020` `96 KiB` IRAM ceiling (`0x40018000`):** Apple's Mini 1G scatter slots `[3]` (`0x40015350..0x40015B9C`, COP decode pump) and `[2]` (`0x40016CA8..0x40017E90`, high IRAM ring/DMA pointers including `FW_RESET_OUTPTRS_IRAM_ADDR = 0x40017E8C`) sit exactly `-0x6000` below Mini 2G (`0x4001B350`/`0x4001CCA8`), strictly under `0x40018000`. Emulated boot verifies `iram_top = 0x40016CA4 < 0x40018000`, and `gapless` allocates **0 B** of new static IRAM (`21,120` B lookahead ring in SDRAM `.bss`).
- **`jack_resume` `board_id == 4` unlock:** Apple's stock `MediaUI::on_headphone_jack_change` (`0x07A738` on 1G, `0x07AA6C` on 2G) skipped auto-pause when `hal_get_board_id() >> 16 == 4`, even though Mini 1G populates active-high `GPIO A7` sense hardware (`0x6000D030`, `0x6000D850`/`0x6000D860`) inside `PP5020` Bank `A..D`. Under `#ifdef TARGET_MINI1G`, `jack_resume.c` bypasses that `!= 4u` guard so `Pause` / `Resume` / `Off` work on both generations.
- **HAL parity (`PP5020` vs `PP5022`):** `common/battery_pct.c` automatically selects the 15-point Li-Ion table at `0x103902A4` when `hw_ver != 7` across FireWire and USB power; `wm87xx_set_volume` (`WM8711_DRV`), `PCF50606` `D2REGC1` Pin 18 `3.3V` (`0x7000008C` mux + `UART1`), and `ScriptVM` (`0x319A18` on 1G == `0x319664` on 2G) operate cleanly on both targets.

## 4. Deterministic Hook Chaining & Shared Subsystems

Several modules need the same ROM site. Each site gets **one** branch to a C/ASM dispatcher compiled with feature preprocessor defines (`FeatureSpec.defines`, e.g. `FEATURE_BROWSE_BACKSTACK`), which calls enabled handlers in a fixed order and finally the original code. Original instruction words are checked (`expected`) before a hook is written, so a drifted ROM fails the build instead of silently corrupting.

| Shared site | Address(es) | Typical sharers |
|---|---|---|
| `Settings` load | `0x0AF228` | `display_opts` (chain head), `bt_accessory`, `iem_audio`, `hw_tone` |
| Factory reset | `0x088CCC` | `display_opts` (chain head), `bt_accessory`, `iem_audio`, `hw_tone` |
| `Settings` menu | `0x070A30`, `0x0C5230`/`0x0C5EA8`, `0x070FA8` | many UI modules (incl. `display_opts` chain head, `bt_accessory`, `jack_resume`) |
| Battery poll / props | `0x099D4C`, `0x099DB8` | `about_battery`, `header_battery` (scroll-safe live `About` `0x2630`/`0x61B2` swap) |
| Headphone jack | `0x14FD78`, `0x14FDC0`, `0x14FD94`, `0x14FDE0`, `0x07D0D4` | `iem_audio`, `jack_resume` |
| Sleep / Wake | `0x0CA444`, `0x0CA2B4`, `0x0CC330` | `bt_accessory`, `sleep_eot` |
| Track lifecycle | `0x047ED0`, `0x047F0C`, `0x10A024` | `smart_scrobble`, `gapless`, `up_next` |
| COP PCM hook | `0x151424` | `hw_tone`, `iem_audio`, `bt_accessory` |
| Wolfson PGA write | `0x146440` | `bt_accessory`, `iem_audio`, `volume_limit` |

Before any hook is added, check it against the Album View bytes (`ALBUM_VIEW_SPANS` in the builder) — they are never overwritten.

## 5. Pixo UI Resource Composer, `ScriptVM`, i18n & Preferences

- **`PixoResourceComposer`** parses the `weiV` resource database (`BMap`/`View`/`Menu`/`Str `/`TCmd`), applies per-feature mutators and re-emits it as a consolidated tail (`116,836` B). Directory tables and payloads stay 4-byte aligned. Canonical counts: `BMap` `97` (`+3`: `0x61B6..0x61B8`), `View` `356`, `Menu` `37` (`Settings 0x278D`: `25` rows), `MAIN Str` `576`, `TCmd` `1` (atoms up to `2341`). `album_view` keeps its **in-place overrides** on `View 0x3313` plus a `TCmd Atom 1867 -> 0x3312` rewrite (`-28` B net tail) while `display_opts` switches `3-Line` / `2-Line` live in SDRAM.
- **Language roots:** `19` (`MAIN` English + `4` localized bundles `deDE`, `esES`, `frFR`, `itIT`, each `399 → 493` with `94` localized UI keys / `376` translated strings, plus `14` English-fallback stock bundles). `i18n` reads from `patches/enhanced_141/i18n/translations.json`.
- **`View` geometry:** new rows are anchored relative to a sibling (`prev.bottom`) so they follow Apple's layout.
- **`TCmd` / `ScriptVM`:** Apple's menu scripting bytecode; the builder has serializers (`tcmd_call`, `tcmd_method`, …) and `validate_tcmd_profile`. Menu actions are new `TCmd` atoms calling native handlers.
- **Custom resource IDs:** reserved range `0x6100..0x61FF`; per-module ranges are in §7. Spare IDs stay unused (e.g. `0x61C3..0x61C7`, `0x61D7..0x61DF`, `0x61FD..0x61FF`).
- **`Compilations` (`artists_comp`, `prefs[0xB39]` bit 0, `1` = Off):** `Settings → Compilations` (`0x61C3`) gates both the Artists-index filter (`0x048E38`) and `Music → Compilations`. Stock `Menu 0x25EE` gains a `Compilations` row after `Albums` (see the menu-editing note below for how it is hidden). The row calls Query selector `0xE6` with `-5` (`actions_artist` → `compilations_script`), which resets the query and installs a sentinel artist filter (`Query+0x270`: length `1`, char `0xFFFF`), then shows the stock Artist-Albums screen (`1942`). `compilations_artist_match_hook` (`0x04C6A8`, inside `Query::item_matches`) maps that sentinel to `track[0x11] & 2`, so every album/song index, queue copy, (songs use stock index order `6`, whose key list at `0x10391CAC` is album → disc → track → … → title → … → artist, i.e. track order inside a mixed-artist album) the per-item match cache and `browse_backstack` restore work unchanged. Emulator checks: `tests/test_compilations_emu.py`.
- **Menu editing (`mutate_lite_menus`, `compilations.c`):** stock hides a Main Menu row with the script call `UI2.159(menu id, row key, 3, visible)` (native `0x5D10C`; selector `3` compares the signed low 16 bits of the row's label word; the item's bit 0 at `item[4]` is the hidden flag read by `0x5D510`). Atom `1728(key, menu, visible)` wraps it and atom `1731` re-applies it for every stock item each time the Main Menu is shown. The build appends calls to `1731` for the `Compilations` (`0x61C7`) and `Queue` (`0x61CB`) Main Menu rows and to the Music screen atom `1924` for all ten `Menu 0x25EE` rows; visibility comes from Query selector `0xE6` with op `-32 - item` (`compilations_script`). Music items are bits of the 16-bit word at `prefs[0xB3A]` (`1` = hidden, props `0x61D0..0x61D9`, listed by `Settings → Music Menu`, `Menu 0x61CE`); the two Main Menu items are bits `0x00800000` / `0x00100000` of the stock mask at `prefs[0xB34]`. `Settings → Hold Menu` (`0x61C9`) and `Settings → On-The-Go` (`0x61CA`) are bits 1 and 2 of `prefs[0xB39]` (`1` = Off): ops `-16` / `-17` gate the Hold-MENU script (atom `1972`) and hide the `Add to On-The-Go` row (key `0x6197`) of each `Options` sheet right after its screen script presents the view. `Settings::get_property` for all of these goes through `compilations_get`. The two `Queue` rows additionally need a live queue (`queue_loaded`: `audio+0x2A4 == query+0x44`, current item owned by it, non-zero count). With On-The-Go Off, `compilations_playlist_count_hook` (`0x0C8364`, the only writer of the Playlists list row count `ui+0x1514` / `VMax 0x3306`) reports one playlist fewer (On-The-Go is always last in `query+0xA7C`), and `play_next_dispatch` refuses the stock add (`op >= -1`).
- **Artist `Options` sheet:** `play_next` kind `5` (staged by op `0xFB800000 - row` from the rewritten Artists-list atom `1962`) selects the artist and then `All` albums with the stock routines (`0x0BEAFC`, `0x0BE920`) and reuses the album walk, so the artist's songs are queued in album / disc / track order.
- **Main Menu order:** `mutate_lite_menus` sorts `Menu 0x2512` by `MAIN_MENU_ORDER` (row ids, the user's order) and `Menu 0x278F` to match, keeping `Reset Main Menu` last. Rows are hidden by key, so position carries no meaning to the firmware.
- **Compilations on the Main Menu:** `Menu 0x2512` gains a row (id / label `0x61C7`) running the same script atom as `Music → Compilations`, and `Menu 0x278F` (`Settings → Main Menu`) gains a toggle row (label `0x61C8`, value prop `0x61C7`). Stock Main Menu items are bits of the mask at `prefs[0xB34]` (`0x068830` maps prop → bit; default `0x00081201`), read through `Settings::get_property`. `0x61C7` uses the unused bit `0x00800000`, handled in `compilations_settings_get_hook` / `compilations_set` (which calls the stock mask setter `0x0C4358`), and reads `On` only while `prefs[0xB39]` bit 0 is clear. Stock `Reset Main Menu` (`0x0B8078`) clears it.
- **Scrolling Now Playing lines (`album_view`):** the artist (`View 0x3312[1]`, `0x3313[1]`) and album (`View 0x3308[2]`) records are rewritten from static text (class `0x15`, `0x58` bytes) to the title's `ScrollingTextView` form (class `0x31`, `0x68` bytes: same layout plus tick `140` ms, dwell `5000` ms, step `4` px, gap `25` px), so these three views move to the resource tail instead of being patched in place.
- **Preferences:** stored in `\iPod_Control\Device\Preferences`; custom settings occupy `prefs[0xB22]` (`display_opts`: `bit 0` = `Now Playing`, `bits 1..3` = `Text Speed`, an unused C alignment pad; `prefs[0xB38]` is live in stock `1.4.1` and never modified) and `0xB39..0xB43` (`bt_accessory` `0xB39`, `iem_audio` `0xB3A`/`0xB3B`, `artist_chrono` `0xB3C`, `hw_tone` `0xB3D`/`0xB3E`, `jack_resume` `0xB3F`, `skip_guard` `0xB41`/`0xB42`, `header_battery` `0xB43`, plus `0xB32..0xB36` for `iem_audio`/`alarm_*`/`hw_tone`). `volume_limit` keeps `VolumeLimit0`/`VolumeLimit1` outside the factory-reset path (a reset never lifts the limit).

## 6. Core Subsystem Designs

### 6.1 Audio engine (`hw_tone`, `iem_audio`, `volume_limit`, `bt_accessory`)
- **`hw_tone` / `iem_audio`:** shelving Bass/Treble biquads run on the COP in `Q2.30`. The 30-bit fractional product is saved with `bic lr, r2, #0xC0000000`. Coefficients are double-buffered (`g_tone_bank[2]`) so the main CPU can publish without tearing. A linear $H_\infty$ headroom pre-gain prevents clipping; `Adaptive` mode uses a 16-frame bass peak limiter. Corner frequency is clamped below `0.42 fs` (< 24 kHz). Both `Reset Flat (0 dB)` (`0x61E5`) and `Reset Default` (`0x6186`) call `View::invalidate` (`0x0008C2DC`) on the active `MenuView` so reset values repaint immediately.
- **`iem_audio`:** hybrid `0.5 dB` `IEM Curve` down to `-79 dB`; `Mono Mix` is `(L + R) >> 1` (bypassed when `g_iem_hp_plugged` shows Line Out use); `Balance` is **cut-only** in `0.5 dB` steps on `R2`/`R3`.
- **`volume_limit`:** `g_vol_limit_cap` is applied after Sound Check, at the `0x146440` PGA write.
- **`bt_accessory` `[Experimental]`:** hooks `hal_set_dock_3v3_mode` (`0x1054D8`) to drive `PCF50606` `D2REGC1` (`3.3 V`) on Pin 18 (`prefs[0xB39] & 1`) for unauthenticated battery-less 30-pin A2DP dongles, with `0 µA` deep-sleep shutdown across both manual/timed sleep (`0x0CA444`) and 2-minute idle auto-sleep (`0x0CA2B4`) plus wake restore (`0x0CC330`). When `Wheel Vol` (`prefs[0xB39] & 2`) is `On`, `g_bt_lo_cfg` applies COP Q15 Line-Out attenuation strictly when 3.5 mm headphones are unplugged (`0 dB` bit-exact when `Off`, never boosting above `0 dBFS`, respecting `Volume Limit` and `IEM Curve`); instant zero-mute (`scale_q15 == 0`) clears `hw_tone` biquad filter state on frame 0 so no tail leaks.

### 6.2 Live session queue, back-stack, jack reliability & gapless (`play_next`, `playlist_actions`, `queue_actions`, `up_next`, `browse_backstack`, `hold_menu`, `jack_resume`, `gapless`)
- The live `Playlist` array (`WORD(query, 0x44)`) is spliced in place; shared playlists are **cloned on write** (detached) before editing.
- `playlist_actions` rewrites `TCmd` atom `1909` to dispatch atom `2339` on `Music -> Playlists`, presenting `Menu 0x6192` (`Play Next`, `Play Last`, `Add to On-The-Go`) or `Menu 0x619B` (`Play Next`, `Play Last`) for a populated active `On-The-Go` playlist via `play_next_dispatch`, safely ignoring empty playlists and evaluating Smart Playlists live.
- `hold_menu` (`TCmd` atom `1972`) jumps straight to the Main Menu from deeper screens (clearing any active `Browse` detour) and toggles the LCD backlight `On`/`Off` when invoked from the Main Menu.
- `jack_resume` runs an asymmetric debounce (`60 ms` unplug / `280 ms` plug-in) at `0x14FD94`, post-sensor handling at `0x14FDE0`, active diamond scrub commit via `0x0002DDB8` on unplug at `0x07AA6C`, and self-healing GPIO state reconciliation (`jr_sync_gpio_obj`) at `0x07D0D4`.
- `up_next` centres the `ListView` across multi-hop jumps and supports in-place row jump.
- `browse_backstack` stores a detour state restored across the full browse hierarchy (including tagged `((atom << 2) | 2)` ScriptVM `HistNode+0x08` normalization via `bb_atom_id`, raw parent-atom unwind, in-place same-view activation at `0x0D59B0` skipping `ViewTransition::start` (`0x0CBAE0`) while rejoining `0x0D59E8..0x0D5AA8` to preserve `vm[0x24]` and `EventDispatcher[0x28]`, staged `Stage 0..3` `Playlist` `query[0x40]`/`query[0x44]` & ancestor index rebuilding, and post-pop `VMax`/viewport sync on `MENU`); Hold-MENU clears it.
- `quick_scroll` maps `"All"` at row `0` of `Artists`/`Albums`/`Composers` deterministically to `#` and classifies leading punctuation as `#` matching Pixo's `0x040CDC` sort order (while honoring host `mhod` sort initials).
- `gapless` uses the `128 KiB` ALAC lookahead ring, `900 ms` `EOF_TICK` polling ceiling (`GAPLESS_EOF_TIMEOUT_US = 900000`), asynchronous CF/Microdrive `PowerManager` client `5` pre-wake (`0x04BC5C(5, 0)` + `0x04BB8C(5, 6000)` at `<= 3500 ms` remaining, re-armed above `8000 ms`), a COP-safe handoff (no cross-core timer poking; the former `gapless_poke_monitor` approach is removed), and Queue-`5` EOF polling that drops from `500 ms` to a `40 ms` fast tail poll (`GAPLESS_FAST_POLL_MS`) during the last `2200 ms` (`GAPLESS_FAST_POLL_WINDOW_MS`).

### 6.3 Smart Scrobble & 1% battery engine
- `smart_scrobble`: scrub-proof delta timer; credit persists across pause/jack/sleep/Repeat One; play counts in the `mhdp` record (`20`-byte record).
- `common/battery_pct.c`: `Q4` EMA of the ADC, 7-step piecewise-linear `batt_div_pct` over Apple's curve, 6-poll Microdrive blanker, Mini 2G (`hw_ver == 7`) power/charging truth table (`ext_or_chg = (ext_raw != 0) || (charge_st == 1)` plus seeded `< 88%` USB attach transient downgrade `charge_st 3 -> 1`), `99%` CV-taper cap while charging, and ratchet against load dips. UI reads return cached state with **zero I²C**; only the `0x099D4C` poll samples the ADC. `header_battery` hooks `0x03BEB4` + `0x0DA800` for per-widget selection (`View 0x334A` widened to `33x10` with right-aligned `[21..23]` `BMap`/`View 0x61B6..0x61B8` `XX% [Icon]`, leaving `View 0x334B` `[0..2]` intact) and cleanly de-duplicates `Settings -> About` (matching tagged `0x1B6E` atom `1755`: `Battery %: On` -> `0x61B2`/`0x61B5` hidden across all power states, `Battery %: Off` -> `0x2630`/`0x2633` shown).

### 6.4 Display & marquee options (`display_opts`)
- `patches/enhanced_141/display_opts/` (`4` B `.bss` `g_display_opts` at `0x14534764`, persisted in `prefs[0xB22]`): backs both inline `Menu 0x278D` cycle rows (`Settings -> Now Playing` `0x61BE` and `Settings -> Text Speed` `0x61BF`), sitting at the chain head of `0x0AF228`, `0x088CCC`, `0x070A30`, and `0x0C5EA8`.
- **Live `Now Playing` layout (`album_view`):** hooks `ViewMgr::init_views` (`0x0492D8`, `np_layout_init_hook`) and `ViewMgr::reload_views` (`0x0DC3D4`, `np_layout_reload_hook`), keeping `ALBUM_VIEW_SPANS` (`0x2634..0x3312`), `View 0x3313` (`B=13`), and `BMap 0x2624`'s `(0x80000002, +4)` parent anchor untouched on disk. `np_layout_apply` switches between `3 Lines` (`bit 0 == 0`) and stock `2 Lines` (`bit 0 == 1`) live in SDRAM; on `2-Line -> 3-Line` transitions it sets `v3322[0xD4] = 1` and relayouts via `0x0C4650` so `TextView` re-fetches Album / Podcast Date mid-track while preserving header `Ch. X of Y` badges in both layouts.
- **5-speed `Text Speed` (`menu_scroll`):** hooks `ScrollingTextView::draw` (`0x05948C`, `menu_scroll_draw_hook`) and `ScrollingTextView::schedule_timer` (`0x0CB914`, `menu_scroll_sched_hook`, replacing superseded `0x0CB938`), handling menu rows (`dwell == 1250`) and Now Playing lines (`dwell == 5000`, same tick/step with a 4x initial and 2.5x mid dwell, so `Slow` equals stock `5000/1500/140 ms`, `4 px`); any other dwell profile stays untouched. Five modes in `bits 1..3`: `Normal` (`140/1250/840 ms`, `8 px`), `Slow` (`140/1250/600 ms`, `4 px`, matching stock Now Playing), `Fast` (`100/750/400 ms`, `8 px`), `Faster` (`70/450/210 ms`, `8 px`), and `Off` (`0x0CC7F4` timer stop + `0x059798` static `...` bypass).

## 7. Complete 40-Module Reference Table

Order is the default `--features` order. "Hook sites" lists up to 5 offsets; the manifest has the complete set.

| # | Flag | Provenance | Source path (`patches/enhanced_141/`) | ROM hook sites | Resource IDs (builder-referenced) | `prefs` offsets |
|---:|---|---|---|---|---|---|
| 1 | `album_view` | Community mod (miniwithAlbumV2-2G) | `display_opts + builder in-place View overrides + Atom 1867 -> 0x3312` | `0x0492D8`, `0x0DC3D4`, `0x070A30`, `0x0C5EA8`, `0x0AF228` (+`0x088CCC`, `View 0x2634..0x3313`) | `0x61BE`, `0x618C..0x618D`, `TCmd 1867` | `0xB22` (`bit 0`) |
| 2 | `gapless` | Ported from ipod-enhanced (4G) | `gapless` | `0x04DB04`, `0x085330`, `0x0872C0`, `0x0A2074`, `0x0A20F8` (+48 more) | — | — |
| 3 | `menu_scroll` | Ported from ipod-enhanced (4G) | `display_opts` | `0x05948C`, `0x0CB914`, `0x070A30`, `0x0C5EA8`, `0x0AF228` (+`0x088CCC`) | `0x61BF`, `0x61C1..0x61C2`, `0x618E..0x618F` | `0xB22` (`bits 1..3`) |
| 4 | `artists_comp` | Ported from ipod-enhanced (4G) | `artists_comp` | `0x048E38`, `0x0BEB30` | — | — |
| 5 | `hold_menu` | Ported from ipod-enhanced (4G) | `builder resource mutator only` | TCmd/View edits | — | — |
| 6 | `volume_limit` | Ported from ipod-enhanced (4G) | `volume_limit` | `0x088D68`, `0x146440`, `0x1C7DC8` | `0x6120..0x6122` | `VolumeLimit0/1` (separate) |
| 7 | `perf_fixes` | Ported from ipod-enhanced (4G) | `perf_fixes` | `0x0511B4`, `0x072C60`, `0x072C88`, `0x08A8C8`, `0x08FB28` (+1 more) | — | — |
| 8 | `np_actions` | Ported from ipod-enhanced (4G) | `np_actions` | `0x1C7EBC`, `0x1C7EC4` | `0x6100..0x6106` | — |
| 9 | `sleep_shortcut` | Ported from ipod-enhanced (4G) | `builder resource mutator (needs `np_actions`)` | TCmd/View edits | `0x6102` | — |
| 10 | `otg_actions` | Ported from ipod-enhanced (4G) | `otg_actions` | `0x1C7EC4` | `0x6100..0x6132` | — |
| 11 | `letters_scroll` | Ported from ipod-enhanced (4G) | `quick_scroll` | `0x028E48`, `0x028E84`, `0x028EB8`, `0x028F84`, `0x03CA9C` (+9 more) | — | — |
| 12 | `disc_headings` | Ported from ipod-enhanced (4G) | `disc_headings` | `0x023384`, `0x024160`, `0x028E84`, `0x028F54`, `0x028F90` (+7 more) | — | — |
| 13 | `scroll_hotpaths` | Ported from ipod-enhanced (4G) | `quick_scroll` | `0x048F38` | — | — |
| 14 | `lcd_serialization` | Ported from ipod-enhanced (4G) | `clock_pomodoro` | `0x0393D8`, `0x0AC56C`, `0x0BD46C`, `0x14B478`, `0x14B698` (+3 more) | — | — |
| 15 | `timer_recovery` | Ported from ipod-enhanced (4G) | `clock_pomodoro` | `0x0D204C`, `0x0D2050`, `0x0D2054` | — | — |
| 16 | `alarm_light` | Ported from ipod-enhanced (4G) | `clock_pomodoro` | `0x070A30`, `0x0B8078`, `0x0C5EA8`, `0x1504A4`, `0x15051C` | `0x6150` | `0xB34` |
| 17 | `alarm_pattern` | Ported from ipod-enhanced (4G) | `clock_pomodoro` | `0x0A9738`, `0x0A9750`, `0x0A9784`, `0x14F738`, `0x14F77C` (+9 more) | — | `0xB34` |
| 18 | `pomodoro` | Ported from ipod-enhanced (4G) | `clock_pomodoro` | `0x0257D0`, `0x0257FC`, `0x02E668`, `0x02E7A8`, `0x03C5BC` (+10 more) | `0x6140..0x6146` | — |
| 19 | `clock_shortcuts` | Ported from ipod-enhanced (4G) | `clock_pomodoro` | `0x068850`, `0x06889C`, `0x0688A0`, `0x0688A4`, `0x06FF58` (+5 more) | `0x6147..0x614A` | — |
| 20 | `media_filter` | Original (1.4.1 Plus) | `media_filter` | `0x046454`, `0x047A54`, `0x0482AC`, `0x048E38`, `0x04A7BC` (+3 more) | — | — |
| 21 | `media_actions` | Original (1.4.1 Plus) | `media_actions` | `0x070A30`, `0x0C5EA8`, `0x1C7EC4` | `0x6160..0x6168` | — |
| 22 | `skip_guard` | Original (1.4.1 Plus) | `skip_guard` | `0x070A30`, `0x0C5EA8`, `0x1C7F34`, `0x1C7F38` | `0x6178..0x6179` | `0xB41`, `0xB42` |
| 23 | `about_battery` | Original (1.4.1 Plus) | `about_battery, common` | `0x071710`, `0x099DB8` | `0x6180..0x6181` | — |
| 24 | `play_next` | Original (1.4.1 Plus) | `play_next` | `0x1C7EDC` | `0x6190..0x61A0` | — |
| 25 | `queue_actions` | Original (1.4.1 Plus) | `builder mutator + `play_next/play_next.c`` | via `play_next` hooks | `0x6190..0x61A6` | — |
| 26 | `browse_actions` | Original (1.4.1 Plus) | `builder mutator + `play_next`/`browse_backstack`` | via `play_next` hooks | `0x6190..0x61B0` | — |
| 27 | `header_battery` | Original (1.4.1 Plus) | `common, header_battery` | `0x03BEB4`, `0x070A30`, `0x071710`, `0x099D4C`, `0x099DB8`, `0x0C5EA8`, `0x0DA800` | `0x61B0..0x61B8` | `0xB43` |
| 28 | `sleep_eot` | Original (1.4.1 Plus) | `sleep_eot` | `0x0705AC`, `0x08549C`, `0x0854DC`, `0x0C5A40`, `0x0CA444` | `0x61C0..0x61C8` | — |
| 29 | `media_restart` | Original (1.4.1 Plus) | `media_restart` | `0x1C7EBC` | `0x6162..0x61D4` | — |
| 30 | `jack_resume` | Original (1.4.1 Plus) | `jack_resume` | `0x070A30`, `0x07AA6C`, `0x07D0D4`, `0x0A2E00`, `0x0A2EC0` (+4 more) | `0x61D4..0x61E0` | `0xB3F` |
| 31 | `np_spoken_meta` | Original (1.4.1 Plus) | `np_spoken_meta` | `0x0714C8`, `0x0714D8`, `0x07154C`, `0x08D57C`, `0x0CAAE0` (+1 more) | `0x61C8..0x61D0` | — |
| 32 | `hw_tone` | Original (1.4.1 Plus) | `hw_tone` | `0x049C14`, `0x070A30`, `0x088CCC`, `0x0A3C4C`, `0x0A3C58` (+6 more) | `0x61E0..0x61F0` | `0xB35`, `0xB36`, `0xB3C`, `0xB3D`, `0xB3E` |
| 33 | `artist_chrono` | Original (1.4.1 Plus) | `artist_chrono` | `0x0463F8`, `0x047980`, `0x048F58`, `0x04A7DC`, `0x070A30` (+1 more) | `0x61F0..0x61F2`, `0x61FC` | `0xB3C` |
| 34 | `browse_backstack` | Original (1.4.1 Plus) | `browse_backstack` | `0x0A4F10`, `0x0A4F7C`, `0x0CC988`, `0x0D59B0` | `0x6190..0x61B0` | — |
| 35 | `up_next` | Original (1.4.1 Plus) | `up_next` | `0x06C350`, `0x070FA8`, `0x0D96CC` | `0x6100..0x61FF` | — |
| 36 | `smart_scrobble` | Original (1.4.1 Plus) | `smart_scrobble` | `0x085154`, `0x0A2220`, `0x0A22EC`, `0x0A2FF0`, `0x0A3FC8` | — | — |
| 37 | `iem_audio` | Original (1.4.1 Plus) | `iem_audio` | `0x070A30`, `0x088CCC`, `0x0AF228`, `0x0C5EA8`, `0x146440` (+3 more) | `0x6182..0x618B` | `0xB32`, `0xB33`, `0xB3A`, `0xB3B` |
| 38 | `playlist_actions` | Original (1.4.1 Plus) | `builder mutator + `play_next/play_next.c`` | via `play_next` hooks (`TCmd 1909, 2339`) | `0x619B..0x619C` | — |
| 39 | `bt_accessory` | Original (1.4.1 Plus) `[Experimental]` | `bt_accessory` | `0x070A30`, `0x088CCC`, `0x0AF228`, `0x0C5EA8`, `0x0CA2B4` (+6 more) | `0x61B9..0x61BD` | `0xB39` |
| 40 | `i18n` | Original (1.4.1 Plus) | ``i18n/translations.json` (builder `mutate_i18n_resources`)` | resource only (`deDE`/`esES`/`frFR`/`itIT`: `94` keys / `376` strings, `493` `Str ` each) | — | — |

Dependencies (`FEATURE_DEPENDENCIES`): `sleep_shortcut`, `otg_actions`, `browse_backstack`→`np_actions`; `disc_headings`, `scroll_hotpaths`→`letters_scroll`; `timer_recovery`, `clock_shortcuts`→`pomodoro`; `alarm_pattern`→`alarm_light`; `media_actions`→`np_actions`+`media_filter`; `skip_guard`, `np_spoken_meta`→`media_filter`; `queue_actions`→`play_next`; `browse_actions`, `playlist_actions`→`queue_actions`; `media_restart`→`media_actions`; `up_next`→`np_actions`+`play_next`.

### Adding feature #41
1. Create `patches/enhanced_141/<name>/` with C (`-Werror`, freestanding, **no division**) and ASM hook files.
2. Add `build_<name>_feature()` returning a `FeatureSpec` (hooks with `expected` words, ptr/vtable edits, defines) and register it in `FEATURE_REGISTRY`; add to `DEFAULT_FEATURES` and `FEATURE_DEPENDENCIES` if needed.
3. If shared hook sites are touched, extend the existing dispatcher via a define rather than adding a second branch.
4. Add a resource mutator if UI is needed; allocate IDs from unused `0x61xx` values and prefs offsets after `0xB4B`.
5. Keep `.data == 0`, `.bss` below `0x145365B0`, and Album View bytes untouched.
6. Add checks to `scripts/verify_build_141.py` (or a companion verifier) and run it for the default set and for your feature alone.

## 8. Offline Verification Suite

- `python3 scripts/verify_build_141.py` audits Mini 2G `build/` artifacts without rebuilding (static ELF/bounds/Album View/Pixo, `ARMv4TEmu`, `ScriptVM`, importing `verify_mini2g_audio.py` and `verify_containers_and_album_view.py`).
- `python3 scripts/verify_battery_precision.py` checks `BP-1..BP-7` for the `1%` battery engine.
- `python3 scripts/verify_mini1g_m1b.py`, `verify_mini1g_m2.py`, and `verify_mini1g_m3.py` audit Mini 1G (`PP5020`, `board_id == 4`) IRAM/boot/gapless, HAL/`jack_resume`/`bt_accessory`, and the full 40-feature / 5-locale `ScriptVM` / `ARMv4TEmu` / container stack (`M3-0..M3-6`).
- `python3 scripts/verify_ipepatch.py` verifies both `v1.2.0` `.ipepatch` packages across Mini 2G & Mini 1G containers (MacPod, WinPod, compact `!ATA`, Apple `7.1.4.1` & `3.1.4.1` + HP `6.1.4.1` `.ipsw`, raw `osos`), cross-generation mismatch rejections, `web/glue.py` & `pixo_patcher.py` auto-detect, and the cross-ROM `0` stock-Apple-bytes audit.
