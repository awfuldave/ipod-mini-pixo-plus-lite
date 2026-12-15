# Pixo OS 1.4.1 Plus Lite — iPod mini 2nd Gen

A lite version of **[Pixo OS 1.4.1 Plus](https://github.com/Rosselman/ipod-mini-pixo-plus)** by Rosselman, custom firmware for the iPod mini. It keeps about half of the original's features, for the 2nd Gen mini only, and adds a **Compilations** menu and editable menus.

Nearly all of the hard work here is the original project's. If you want everything it does (podcast and audiobook tools, scrobbling, lyrics, alarms, volume limit, more languages, 1st Gen support, an easy installer), **use [the original](https://github.com/Rosselman/ipod-mini-pixo-plus)**. This is an unofficial fork, so please don't report its bugs there.

[User manual](docs/USER_MANUAL.md) · [Architecture](docs/ARCHITECTURE.md) · [License](LICENSE)

> [!WARNING]
> Flashing firmware can leave an iPod unable to boot until you restore it. Keep the backup the flasher makes. You use this at your own risk.

## What this fork adds

- **Compilations:** `Music → Compilations` lists compilation albums, and artists who only appear on compilations no longer fill up `Artists`. One setting, `Settings → Compilations`, turns both on or off.
- **Music Menu editing:** `Settings → Music Menu` shows or hides each row of the Music menu. `Settings → Main Menu` gains Compilations, Queue and Search.
- **Queue in the menus:** open the live queue from the Music menu or the Main Menu, not just from Now Playing.
- **Queue a whole artist:** hold Select on an artist for `Play Artist Next`, `Play Artist Last` or `Add to On-The-Go`.
- **Fixed A–Z scrolling:** the letter shown while you spin through `Artists` now matches the list. Names starting with an article in any language used to show the wrong letter: "La Femme" sits under L but showed F.
- **Scrolling Now Playing lines:** long artist and album names scroll, as well as the title.
- **On/Off settings** for Hold Menu and On-The-Go.
- A fixed menu order, the same in the Main Menu and the Music menu.

## What it keeps from the original

- Gapless playback (ALAC, AAC, and MP3 with LAME tags)
- Play Next / Play Last for songs, albums and playlists, and the live queue screen
- Search across artists, albums and songs
- Three-line Now Playing screen, scrolling menu text, A–Z quick scroll
- Bass and treble EQ
- Albums by year inside an artist, and Browse Album / Browse Artist
- Battery percentage
- Hold MENU to jump to the Main Menu
- Headphone Jack Mode, as an optional extra (`--add jack_resume`)

## What it leaves out

1st Gen support, podcast and audiobook tools, scrobbling, lyrics, stopwatch, screen lock, skip when shuffling, Pomodoro, alarm and clock extras, the End of Track sleep timer, volume limit, in-ear curve, balance and mono, Bluetooth adapter support, disc headings, translations of the new menu text, and the original's patch files and installers.

## Status

It is based on the original's v1.2.x code, with Search, the newer queue features and several fixes brought over from v1.3.1.

- The lite build has been installed and used on two iPod mini 2nd Gens.
- The parts brought over from v1.3.1 (Search, the queue's time-left line and `Save to On-The-Go`, and the gapless, battery and Play Next fixes) **pass emulator tests but have not yet been tried on a real iPod** in this build.

## Install

There is nothing prebuilt to download. You build the firmware from your own copy of Apple's 1.4.1 firmware; nothing from Apple is included here.

### Which mini do I have?

You need a **2nd Gen** (2005): `4GB` or `6GB` is engraved on the back, and the Click Wheel labels match the case colour. The 1st Gen has no capacity on the back and grey labels. The build refuses 1st Gen firmware.

### 1. Set up

You need Python 3.9 or newer and the Arm GNU Toolchain (`arm-none-eabi-gcc`, 13.2.Rel1 is what this is built with). Either have it on your `PATH` or unpack it into `.toolchain/`, where the flasher will find it.

```sh
python3 -m venv .venv
.venv/bin/pip install pyelftools
```

### 2a. Flash from a Mac

This is how the build has been installed so far. For a Mac-formatted iPod, connected and charged:

```sh
.venv/bin/python scripts/pixo_flasher.py --dry-run   # back up and build only
.venv/bin/python scripts/pixo_flasher.py             # back up, build, confirm, write, verify
```

It backs up the iPod's firmware partition to `build/ipod-backups/`, builds from that backup, asks you to type `YES`, writes the result, reads it back to check, and ejects the iPod. `sudo` is used only for reading and writing the disk.

- **Undo:** `.venv/bin/python scripts/pixo_flasher.py --restore build/ipod-backups/<backup>.bin`
- **Headphone Jack Mode:** add `--add jack_resume`, on this and every later flash.
- **More than one iPod, or a Windows-formatted one:** name the firmware partition, for example `--partition /dev/disk4s2`. Check the number with `diskutil list external physical` first.

### 2b. Or restore a built IPSW

1. Download Apple's [`iPod_7.1.4.1.ipsw`](https://secure-appldnld.apple.com/iPod/SBML/osx/bundles/061-2690.20060912.PdMin/iPod_7.1.4.1.ipsw) into `baselines/` (SHA-256 `8811a6c77cd478c1051c1a3de0aef26b2f341abdd76ae040a046c49d6a949ae9`).
2. Build it, with the toolchain on your `PATH`:
   ```sh
   .venv/bin/python scripts/build_enhanced_141.py --input baselines/iPod_7.1.4.1.ipsw --output build/lite.ipsw --skip-verify
   ```
3. In Finder or iTunes, hold **Option** (Mac) or **Shift** (Windows), click **Update** (keeps your music) or **Restore** (erases the iPod), and choose `build/lite.ipsw`.

To go back to Apple's firmware, do step 3 with Apple's original file.

## Tests

After the build command above:

```sh
.venv/bin/python tests/test_compilations_emu.py
```

`--skip-verify` is needed because the original's verifier expects its full feature set.

## Credits

- **[Rosselman / Franco Rossel](https://github.com/Rosselman/ipod-mini-pixo-plus)** — Pixo OS 1.4.1 Plus, which this is cut down from
- **[sd-zhang](https://github.com/sd-zhang/ipod-enhanced)** — iPod Enhanced, where gapless playback and the patching approach began
- **miniwithAlbumV2-2G** — the three-line Now Playing layout

The changes in this fork were written with [Claude Code](https://claude.com/claude-code).

[MIT License](LICENSE), same as the original. Apple, iPod and iPod mini are trademarks of Apple Inc. This project is not affiliated with Apple.
