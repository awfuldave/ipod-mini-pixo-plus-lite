# Pixo OS 1.4.1 Plus Lite — User Manual

For the **iPod mini 2nd Generation**. This is the [original Pixo OS 1.4.1 Plus manual](https://github.com/Rosselman/ipod-mini-pixo-plus/blob/main/docs/USER_MANUAL.md), cut down to the features in this lite fork and extended with the ones it adds.

## Table of Contents

- [Chapter 1: Welcome and Updated Controls](#chapter-1-welcome-and-updated-controls)
  - [1.1 What Is This?](#11-what-is-this)
  - [1.2 Click Wheel and Long-Press Gestures](#12-click-wheel-and-long-press-gestures)
  - [1.3 Automatic Horizontal Text Scrolling](#13-automatic-horizontal-text-scrolling)
- [Chapter 2: Now Playing and Music Playback](#chapter-2-now-playing-and-music-playback)
  - [2.1 Three-Line Now Playing Screen](#21-three-line-now-playing-screen)
  - [2.2 True Gapless Playback](#22-true-gapless-playback)
  - [2.3 Music Now Playing Action Menu](#23-music-now-playing-action-menu)
- [Chapter 3: Queueing and Live Session Control](#chapter-3-queueing-and-live-session-control)
  - [3.1 Queueing Individual Songs: Play Next and Play Last](#31-queueing-individual-songs-play-next-and-play-last)
  - [3.2 Queueing Full Albums: Play Album Next and Play Album Last](#32-queueing-full-albums-play-album-next-and-play-album-last)
  - [3.3 The Live Playing Queue Screen](#33-the-live-playing-queue-screen)
  - [3.4 Enhanced On-The-Go Playlist Tools and Session Safety](#34-enhanced-on-the-go-playlist-tools-and-session-safety)
  - [3.5 Queueing Playlists (Playlists Hold-Select Menu)](#35-queueing-playlists-playlists-hold-select-menu)
- [Chapter 4: Browsing and Organizing Your Library](#chapter-4-browsing-and-organizing-your-library)
  - [4.1 Accelerated A–Z Quick-Scroll](#41-accelerated-az-quick-scroll)
  - [4.2 Chronological or Alphabetical Artist Discographies](#42-chronological-or-alphabetical-artist-discographies)
  - [4.3 Choosing What the Main Menu and Music Menu Show](#43-choosing-what-the-main-menu-and-music-menu-show)
  - [4.4 Clean Artists Menu (Compilation Filtering)](#44-clean-artists-menu-compilation-filtering)
  - [4.5 Contextual Browse Album and Browse Artist with a MENU Back-Stack](#45-contextual-browse-album-and-browse-artist-with-a-menu-back-stack)
  - [4.6 Library Search (Music → Search)](#46-library-search-music--search)
- [Chapter 5: Sound, Equalizer and Earphone Output](#chapter-5-sound-equalizer-and-earphone-output)
  - [5.1 Shelving Equalizer and Zero-Clipping Protection](#51-shelving-equalizer-and-zero-clipping-protection)
  - [5.2 Headphone Jack Mode (optional, not in the default build)](#52-headphone-jack-mode-optional-not-in-the-default-build)
- [Chapter 6: Battery, Reset Behavior and System Reliability](#chapter-6-battery-reset-behavior-and-system-reliability)
  - [6.1 Precision Battery Percentage (Header and About)](#61-precision-battery-percentage-header-and-about)
  - [6.2 Reset All Settings Behavior](#62-reset-all-settings-behavior)
  - [6.3 Under-the-Hood Display and Input Reliability](#63-under-the-hood-display-and-input-reliability)
- [Chapter 7: Quick-Reference Appendix](#chapter-7-quick-reference-appendix)
  - [7.1 Complete Button and Hold-Gesture Cheat Sheet](#71-complete-button-and-hold-gesture-cheat-sheet)
  - [7.2 Complete Settings Menu Map (23 Rows in Exact On-Screen Order)](#72-complete-settings-menu-map-23-rows-in-exact-on-screen-order)

## Chapter 1: Welcome and Updated Controls

### 1.1 What Is This?

Apple's last firmware for the iPod mini has no live queue, no gapless playback and no search. [Pixo OS 1.4.1 Plus](https://github.com/Rosselman/ipod-mini-pixo-plus) adds those and much more; this lite fork keeps a smaller set and adds a Compilations menu and editable menus. It looks and feels like Apple's original.

- **How to install it:** see the [README](../README.md#install).
- **How to confirm it is installed:** the version line in `Settings → About` reads **`1.4.1 Plus`**.
- **Language:** the new menu text is in English only. Apple's own menus still follow `Settings → Language`.

### 1.2 Click Wheel and Long-Press Gestures

You already know the basic controls. This table recaps them and adds the two gestures this firmware introduces.

| Control | Press | Press and hold |
| --- | --- | --- |
| **Click Wheel (rotate)** | Scroll lists, change volume on Now Playing, scrub the song | Spin quickly on a long alphabetical list to show the A–Z jump overlay ([4.1](#41-accelerated-az-quick-scroll)) |
| **Select (center)** | Choose the highlighted row; toggle a value | **Open an action sheet** for the highlighted row (see below) |
| **MENU** | Go back one screen | **Jump straight to the Main Menu** from anywhere; **when already on the Main Menu, toggle the LCD backlight `On` / `Off`** |
| **Play/Pause** | Play or pause | Put the iPod to sleep |
| **\|<<  /  >>\|** | Previous song / next song; first press after 3 seconds restarts the song | Rewind / fast-forward |

**Hold-Select: contextual action sheets.** Without this firmware, holding Select on a song immediately flashes an On-The-Go add. With this firmware, holding Select opens an action sheet that depends on where you are:

| Where you hold Select | Action sheet title | What you get |
| --- | --- | --- |
| Music Now Playing | `Now Playing` | Queue, browse, shuffle, repeat, On-The-Go ([2.3](#23-music-now-playing-action-menu)) |
| A song row in any list | `Options` | `Play Next`, `Play Last`, browse, On-The-Go ([3.1](#31-queueing-individual-songs-play-next-and-play-last)) |
| An album row | `Options` | `Play Album Next`, `Play Album Last`, browse, On-The-Go ([3.2](#32-queueing-full-albums-play-album-next-and-play-album-last)) |
| A playlist row (`Music → Playlists`) | `Options` | `Play Next`, `Play Last`, `Add to On-The-Go` (2-row `Play Next` / `Play Last` on a populated `On-The-Go` playlist) ([3.5](#35-queueing-playlists-playlists-hold-select-menu)) |
| An artist row (`Music → Artists`) | `Options` | `Play Artist Next`, `Play Artist Last`, `Add to On-The-Go` ([3.5](#35-queueing-playlists-playlists-hold-select-menu)) |
| A row inside `Queue` | `Queue Options` | `Move to Play Next`, `Remove from Queue`, `Clear Upcoming`, `Save to On-The-Go` ([3.3](#33-the-live-playing-queue-screen)) |

> [!TIP]
> After a long press, simply let go of Select. The button release is swallowed by the iPod, so you will never accidentally click the first row of the sheet.

**Hold-MENU: instant Main Menu & backlight toggle.** Hold MENU on any deeper screen and the iPod jumps directly to the Main Menu (and clears any active `Browse` detour) without the slow slide-back animation. Hold MENU **while already on the Main Menu** to toggle the LCD backlight `On` or `Off`.

**Setting:** `Settings → Hold Menu` — `On` (factory default) gives the behaviour above; `Off` restores Apple's: Hold MENU toggles the backlight on every screen and never jumps to the Main Menu. `Reset All Settings` returns it to `On`.

### 1.3 Automatic Horizontal Text Scrolling

Without this feature, a long title in a highlighted row is cut off at the screen edge. Pixo OS 1.4.1 Plus scrolls the highlighted row sideways automatically (a marquee), so you can read the full name without opening the song.

- Works on the highlighted row of the library lists (songs, artists, albums, genres, composers and similar lists) and inside the action sheets and the `Queue`.
- The text pauses briefly at the start, scrolls to the end, pauses, and repeats. Moving the highlight to another row stops it immediately.
- Rows that already fit on the screen never scroll.
- The Now Playing screen follows `Text Speed` too, with a longer pause before each line starts moving (`Normal` / `Slow` 5 s, `Fast` 3 s, `Faster` 1.8 s). `Slow` is exactly Apple's own Now Playing scroll; `Off` shows static `...` truncation.

**Setting:** `Settings → Text Speed` — press Select to cycle among five horizontal marquee speeds in menus:

| Value | Behavior |
| --- | --- |
| `Normal` (factory default) | Standard Pixo OS 1.4.1 Plus marquee speed |
| `Slow` | Smooth `4 px` step cadence matching the stock Now Playing screen |
| `Fast` | Faster marquee scrolling |
| `Faster` | Fastest marquee scrolling |
| `Off` | Stock static `...` truncation (no menu scrolling) |

## Chapter 2: Now Playing and Music Playback

### 2.1 Three-Line Now Playing Screen

The Now Playing screen normally makes you choose how much information to see. Pixo OS 1.4.1 Plus shows **Title**, **Artist** and **Album** at the same time on three lines, with spacing refined so the progress bar, the scrub diamond, the star rating and the volume bar still fit cleanly on the 138 × 110 pixel monochrome screen.

- Long lines scroll: the title, artist and album lines each scroll on their own when they do not fit (stock scrolls the title only), all following `Settings → Text Speed`.

**Setting:** `Settings → Now Playing` — press Select to switch live between:

| Value | Behavior |
| --- | --- |
| `3 Lines` (factory default) | Shows **Title**, **Artist**, and **Album** |
| `2 Lines` | Restores Apple's classic **Title** and **Artist** layout immediately, even mid-track |

### 2.2 True Gapless Playback

Without this feature, a few hundredths of a second of silence separate consecutive songs, which ruins live albums, DJ mixes, concept albums and classical movements. Pixo OS 1.4.1 Plus plays consecutive tracks **sample-accurately with zero silence**.

| Format | Gapless result |
| --- | --- |
| **ALAC** (Apple Lossless) | Seamless, sample-accurate |
| **AAC** (`.m4a`) | Seamless; encoder padding removed |
| **MP3** with LAME timing tags | Seamless; encoder padding removed |

- There is nothing to switch on. Gapless playback is automatic wherever one track follows another in the playing order, including shuffled order.
- MP3 files must carry the standard LAME gapless header (most modern encoders write it) so the iPod can trim the encoder delay.
- The zero-silence handoff applies when consecutive tracks share the same sample rate, which is always true inside an album. If you shuffle across files with mixed sample rates (for example `44.1 kHz` and `48 kHz`), the Wolfson DAC has to re-clock between them, so that one transition may not be perfectly seamless. Gapless handoff works with `Play Next`, the `Queue` and `Repeat` set to `All` (the last song runs into the first, unless `Shuffle` is on). `Repeat` set to `One` uses Apple's normal restart.
- On players with CompactFlash, SD (iFlash) or Microdrive storage that sleeps between reads, the iPod wakes the storage about `3.5` seconds before a track ends so the next song starts without a gap.

### 2.3 Music Now Playing Action Menu

Hold Select on the Music Now Playing screen to open the `Now Playing` action sheet. Everything you would normally dig through menus for is one hand away.

| Row | What it does |
| --- | --- |
| `Queue` | Opens the live queue ([3.3](#33-the-live-playing-queue-screen)) |
| `Browse Album` | Shows the songs of the current song's album ([4.5](#45-contextual-browse-album-and-browse-artist-with-a-menu-back-stack)) |
| `Browse Artist` | Shows the current artist's albums |
| `Shuffle` | Press Select to cycle `Off`, `Songs`, `Albums` |
| `Repeat` | Press Select to cycle `Off`, `One`, `All` |
| `Add to On-The-Go` | Appends the playing song to On-The-Go (the playlist holds up to 1,000 songs) and closes the sheet. The row is hidden while you are playing the On-The-Go playlist itself, and when `Settings → On-The-Go` is `Off` |

- `Shuffle` and `Repeat` change their value on the sheet itself, so you can see the result immediately.

## Chapter 3: Queueing and Live Session Control

### 3.1 Queueing Individual Songs: Play Next and Play Last

The iPod mini has no queue: you pick a song and the rest of the list follows. Pixo OS 1.4.1 Plus lets you line up songs without interrupting what is playing.

**How:** highlight any song row in a list, then **hold Select**. The `Options` action sheet appears.

| Row | Result |
| --- | --- |
| `Play Next` | Places the song immediately after the current track. If you queue several, the most recent one plays first (last-in, first-out). |
| `Play Last` | Appends the song to the end of the queue. Several `Play Last` songs play in the order you added them (first-in, first-out). |
| `Browse Album` | Opens that song's album ([4.5](#45-contextual-browse-album-and-browse-artist-with-a-menu-back-stack)) |
| `Browse Artist` | Opens that song's artist |
| `Add to On-The-Go` | Adds the song to On-The-Go. On rows inside the On-The-Go playlist itself, the sheet offers `Remove from On-The-Go` instead (never both) |

- Works while playing, while paused, with `Shuffle` on, or when nothing is playing (the song simply becomes the start of a new queue).
- The current song is never interrupted and your play position never changes.
- If an action cannot be completed, the iPod briefly shows `Unavailable`.

### 3.2 Queueing Full Albums: Play Album Next and Play Album Last

Hold Select on an **album row** to open its `Options` sheet.

| Row | Result |
| --- | --- |
| `Play Album Next` | Splices every track of the album, in album order (track 1 through the last), right after the current song |
| `Play Album Last` | Appends the whole album, in album order, to the end of the queue |
| `Browse Artist` | Opens the album artist's albums |
| `Add to On-The-Go` | Adds the album to On-The-Go. Album sheets only ever offer `Add`; there is no `Remove from On-The-Go` on an album row |

- **Shuffle already on.** If `Shuffle` (`Songs` or `Albums`) is already on when you choose `Play Album Next` or `Play Album Last`, the album's tracks are spliced into the active queue in sequential album order (track 1 through the last track) without being scrambled.
- **Shuffle turned on later.** Queued album tracks are not permanently locked in place: if you turn `Shuffle` (`Songs`) on **after** queueing an album, the iPod reshuffles the entire session queue, including those tracks.
- Like single songs, queueing an album never interrupts playback.

### 3.3 The Live Playing Queue Screen

Without this screen, you cannot see what is coming. The `Queue` shows the real playing sequence, including the order created by `Shuffle`.

**Open it:** `Now Playing → Hold Select → Queue`, or from a menu:

- `Music → Queue` (first row of the Music menu, shown by default; switch it off in `Settings → Music Menu`).
- `Queue` at the top of the Main Menu (`Off` by default; switch it on in `Settings → Main Menu`).
- The menu rows only appear while there is a queue, i.e. a song is loaded (playing or paused); with nothing queued they are hidden, like Apple's `Now Playing` row. Opened from a menu, MENU returns to that menu.

- The list **opens centered on the current song**, marked by a **speaker icon**. The currently loaded song is always marked this way; whether it is playing or paused is shown, as on other menus, by the play/pause indicator in the top-left corner of the status bar.
- The order shown matches what will actually play, with `Shuffle` `Off`, `Songs` or `Albums`.
- It updates live: when a track ends, the speaker icon moves to the next row without stealing your scroll position.
- **Click any row to jump there.** Playback jumps in place without rebuilding the queue and without reshuffling or wiping the songs you added.
- **Click the row that is already playing** to return to Now Playing without restarting the song.
- Long titles scroll automatically.

A line under the title shows how many songs and how much time are left, updating as the music plays.

**Queue Options** (hold Select on a row; the sheet is titled `Queue Options`):

| Row | Appears on | Result |
| --- | --- | --- |
| `Move to Play Next` | Any row except the current song | Moves that song to directly after the current song |
| `Remove from Queue` | Any row except the current song | Removes that song from the queue |
| `Clear Upcoming` | Any row | Removes every song after the current one |
| `Save to On-The-Go` | Any row; hidden while `Settings → On-The-Go` is `Off` | Adds the current song and everything after it to On-The-Go (up to its 1,000-song limit; if they do not all fit, nothing is added) |

- **Self-removal protection.** The song that is playing can never be moved or removed. If playback reaches a song while its sheet is open, the iPod shows `Unavailable` instead of disturbing playback.
- If the current song is the last one in the queue, holding Select on it does nothing.
- If the song is already next, `Move to Play Next` is a harmless no-op.
- After `Clear Upcoming`, the current song plays to the end and then stops (or repeats, if `Repeat` is `One` or `All`).

### 3.4 Enhanced On-The-Go Playlist Tools and Session Safety

The On-The-Go playlist is your scratch pad for tonight's listening. Pixo OS 1.4.1 Plus makes the controls context-aware and protects your saved playlists.

- **Context-aware row.** The Now Playing sheet offers `Add to On-The-Go`, which appends the current song (the playlist holds up to 1,000 songs). The row is hidden while you are playing the On-The-Go playlist itself. On song rows, `Remove from On-The-Go` appears only inside the On-The-Go playlist, and album rows only ever offer `Add to On-The-Go`.
- **Safe editing.** If you started playback from either your On-The-Go playlist or any playlist synced from your computer, your first queue edit (`Play Next`, `Play Last`, `Move to Play Next`, `Remove from Queue`, `Clear Upcoming`) automatically detaches a live copy of the session, so your saved playlists are never altered.
- When On-The-Go cannot be changed (for example, it already holds 1,000 songs), the iPod shows `On-The-Go Unavailable`.

**Setting:** `Settings → On-The-Go` — `On` (factory default) or `Off`. `Off` removes On-The-Go from the interface: the `Add to On-The-Go` row disappears from every `Options` sheet (songs, albums, artists and playlists), the `On-The-Go` entry is no longer listed in `Music → Playlists`, and Apple's hold-Select shortcut in the remaining lists (for example `Genres` and `Composers`) no longer adds anything. Songs already in On-The-Go are kept and come back when you switch the setting `On` again. `Reset All Settings` returns it to `On`.

### 3.5 Queueing Playlists (Playlists Hold-Select Menu)

Without this feature, holding Select on a playlist in `Music → Playlists` immediately adds its entire contents to On-The-Go. Pixo OS 1.4.1 Plus replaces that surprise dump with a contextual `Options` action sheet.

**How:** highlight any playlist row in `Music → Playlists`, then **hold Select**.

| Playlist row | Action sheet rows | Result |
| --- | --- | --- |
| Any standard or Smart Playlist (non-empty) | `Play Next`, `Play Last`, `Add to On-The-Go` | Splices all tracks of the playlist into the queue (or appends them to On-The-Go) |
| Active `On-The-Go` playlist (when populated) | `Play Next`, `Play Last` | Queues your current On-The-Go tracks right after the current song or at the end of the queue |
| Empty playlist (or empty `On-The-Go`) | *(ignored)* | Safely does nothing so empty lists never interrupt playback or show spurious errors |

**Artists.** Holding Select on an artist in `Music → Artists` (any row except `All`) opens the same kind of sheet: `Play Artist Next`, `Play Artist Last` and `Add to On-The-Go`. All of the artist's songs are queued album by album, each album in disc and track order.

- **Live Smart Playlists.** Smart Playlists are evaluated live when you queue them, so track filters such as play counts or ratings reflect your current iPod state.
- **Non-disruptive & session-safe.** Queueing a playlist never interrupts the playing track and automatically detaches a live session copy before modifying the queue, keeping your saved playlists untouched.

---

## Chapter 4: Browsing and Organizing Your Library

### 4.1 Accelerated A–Z Quick-Scroll

On a library with thousands of songs, turning the wheel one click at a time is slow. **Spin the Click Wheel quickly** on a long alphabetical list and an overlay shows the letter you are passing, jumping from letter to letter instead of row to row. Slow down and you are back to normal row-by-row scrolling.

- Letters are grouped with accents folded away: `Á` files under **A**, `É` under **E**, `Ñ` under **N**, `Ø` under **O**, `ß` under **S**.
- Leading spaces are ignored; digits and punctuation/symbols sort before letters and group together under **#**, and `"All"` at row 0 of Artists, Albums, and Composers maps consistently to **#**.
- If your sync software provides sort names (for example, "Beatles, The" sorting under B), the overlay uses them.
- Index scanning is optimized so even very large lists jump without lag.

### 4.2 Chronological or Alphabetical Artist Discographies

Apple lists an artist's albums alphabetically. Pixo OS 1.4.1 Plus lets you choose.

**Setting:** `Settings → Artist Albums` — press Select to switch between:

| Value | Order |
| --- | --- |
| `Title` (factory default) | Alphabetical, exactly like Apple's firmware |
| `Year+` | Oldest release first; albums without a year stay at the bottom; albums from the same year sort `A–Z` |
| `Year-` | Newest release first; albums without a year stay at the bottom; albums from the same year sort `A–Z` |

- The top-level `Music → Albums` list **always stays alphabetical**; this setting affects the albums inside an artist.
- In both `Year+` and `Year-`, the artist's `All` entry plays albums in your chosen chronological order while keeping forward disc and track order (`Disc 1..N`, `Track 1..M`) inside each album.
- On a `Year+` or `Year-` sorted list the A–Z jump overlay stays out of the way, since letters would be meaningless.

### 4.3 Choosing What the Main Menu and Music Menu Show

Both top-level menus can be edited on the iPod, the way later iPods allow.

- **`Settings → Main Menu`** is Apple's list with three additions, `Compilations`, `Queue` and `Search`, in this build's Main Menu order: `Queue`, `Music`, `Playlists`, `Artists`, `Albums`, `Songs`, `Compilations`, `Genres`, `Composers`, `Podcasts`, `Audiobooks`, `Search`, `Extras`, `Clock`, `Contacts`, `Calendar`, `Notes`, `Games`, `Backlight`, `Sleep`, `Shuffle Songs`, `Now Playing`, `Settings`. The order is fixed in the build (`MAIN_MENU_ORDER` in `scripts/build_enhanced_141.py`). The additions are `Off` by default; `Reset Main Menu` and `Reset All Settings` turn them `Off` again.
- **`Settings → Music Menu`** is new. It lists every row of the `Music` menu in order — `Queue`, `Playlists`, `Artists`, `Albums`, `Songs`, `Compilations`, `Genres`, `Composers`, `Podcasts`, `Audiobooks`, `Search` (the same order as the Main Menu) — each `On` or `Off`. Everything is `On` by default and after `Reset All Settings`.
- `Queue` only appears (in either menu) while a song is loaded.
- `Compilations` only appears (in either menu) while `Settings → Compilations` is `On`.
- Changes apply the next time the menu is shown.

### 4.4 Clean Artists Menu (Compilation Filtering)

A single "Various Artists" compilation can add hundreds of one-song artists to `Music → Artists`. With `Settings → Compilations` set to `On` (the default), artists that appear only on compilation tracks are hidden from the `Artists` list and a `Compilations` entry appears in the `Music` menu, right after `Songs`.

- `Music → Compilations` lists every album that contains compilation tracks. Albums are listed alphabetically. Inside an album only its compilation tracks are listed, in disc and track-number order regardless of each track's artist. `All` at the top lists every compilation song album by album, each album in track order.
- `Settings → Compilations` → `Off` restores the stock behaviour: the `Compilations` entry disappears and every artist is listed again. One setting controls both.
- The `Music` row can also be hidden on its own in `Settings → Music Menu` ([4.3](#43-choosing-what-the-main-menu-and-music-menu-show)).
- `Reset All Settings` returns it to `On`.
- **On the Main Menu:** `Settings → Main Menu → Compilations` (after `Songs`, `Off` by default) adds the same `Compilations` list to the Main Menu, like any other Main Menu item. It only appears while `Settings → Compilations` is `On`; `Reset Main Menu` and `Reset All Settings` turn it back `Off`.

- Compilation albums and all of their songs remain in `Music → Albums`, `Music → Songs`, `Music → Genres` and your playlists.
- An artist who also has non-compilation songs still appears normally.

### 4.5 Contextual Browse Album and Browse Artist with a MENU Back-Stack

Hearing a song and wanting more from the same album or artist normally means backing out and starting a new search. Now you can jump straight there.

**From Now Playing:** hold Select, then choose `Browse Album` or `Browse Artist`.
**From any song list:** hold Select on a song and choose `Browse Album` or `Browse Artist`. Album rows offer `Browse Artist`.

The destination screen is headed `Album Songs` (for an album) or `Artist Albums` (for an artist).

- **One-step return.** Press **MENU** and you return across the full hierarchy—including custom Playlists and ancestor screens—with the exact highlighted row and scroll position restored.
- **Single detour.** While you are inside a detour, nested `Browse Album` and `Browse Artist` rows are hidden from the sheets so that MENU never becomes a maze.
- Starting playback from inside a detour works normally; MENU walks back through Now Playing and then restores your original list.
- **Hold-MENU resets the detour.** Jumping straight to the Main Menu with Hold-MENU also clears an active `Browse` detour, so a later MENU press never tries to return to it.

### 4.6 Library Search (Music → Search)

Without this feature, finding a specific artist, album or song in a large library means scrolling through alphabetical lists or using the A–Z quick-scroll overlay. Pixo OS 1.4.1 Plus adds a clean incremental search screen inspired by later iPod models—using the library index already in memory so searching causes zero extra disk spin-ups.

**Navigation:** `Music → Search` (last row of the `Music` menu; switch it off in `Settings → Music Menu`), or put `Search` on the Main Menu in `Settings → Main Menu` (`Off` by default).

- **Everything in one search:** Searches across **Artists** (badged **`[A]`**), **Albums** (badged **`[L]`**), and **Songs** (badged **`[S]`**), returning up to 64 matches for queries up to 24 characters.
- **Smart matching:** Case- and accent-insensitive (`é` matches `e`, `ñ` matches `n`, `ß` matches `ss`), ranking matches at the start of any word ahead of mid-word matches.
- **Live top-3 preview while typing:** As you enter each character, the upper half of the screen shows the first three matches immediately alongside the `Matches` (or `No Matches`) status line.

**Typing Mode (Character Bar)**

| Control | Action |
| --- | --- |
| **Click Wheel** | Scroll along the character ribbon (`a–z`, `0–9`, `clr`, `Done`) |
| **Select** | Add the highlighted character; clear the entire query on `clr`; open the full Results list on `Done` (when at least one match exists) |
| **Hold Select** | Jump directly from anywhere on the ribbon to the full Results list (when matches exist) |
| **>>\|** (short press) | Insert a space |
| **\|<<** (short press) | Backspace (delete the last character) |
| **MENU** | Leave `Search` |
| **Play/Pause** | Play or pause current audio (hold to sleep) |

**Results List Mode**

The full Results list shows five matches at a time with a scrollbar, disclosure chevrons on artists and albums, and automatic horizontal marquee scrolling on the highlighted match (following `Settings → Text Speed`).

| Control | Action |
| --- | --- |
| **Click Wheel** | Scroll through all matches |
| **Select** | Open an Artist (`[A]`) to view their albums, open an Album (`[L]`) to view its songs, or play a Song (`[S]`) immediately (queueing the matching songs) |
| **Hold Select** | On a Song (`[S]`) or Album (`[L]`), open the `Options` sheet (`Play Next`, `Play Last`, `Browse Album` / `Browse Artist`, `Add to On-The-Go` or album equivalents); on an Artist (`[A]`), open that artist's albums |
| **\|<<  /  >>\|** | Previous / next track playback control without leaving the results list |
| **MENU** | Return to the character bar with your query preserved to refine it (press `MENU` again to leave `Search`) |

---

## Chapter 5: Sound, Equalizer and Earphone Output

### 5.1 Shelving Equalizer and Zero-Clipping Protection

Apple's `Settings → EQ` offers 22 software presets that boost the signal and can clip on loud music, and it also follows the EQ tag stored with each song in iTunes. Pixo OS 1.4.1 Plus **permanently bypasses Apple's 22-preset software EQ and the per-track EQ tags** and replaces `Settings → EQ` with high-precision shelving filters that run on the dedicated `PP5022` audio coprocessor.

**Navigation:** `Settings → EQ`

| Row | Values | Factory default | Notes |
| --- | --- | --- | --- |
| `Bass` | `-6.0 dB` to `+9.0 dB` in `1.5 dB` steps | `0.0 dB` | Press Select to step; the change is heard live |
| `Treble` | `-6.0 dB` to `+9.0 dB` in `1.5 dB` steps | `0.0 dB` | Same range as Bass |
| `Mode` | `Adaptive`, `130 Hz`, `200 Hz` | `Adaptive` | Bass shelf behavior (see below) |
| `Treble Freq` | `8 kHz`, `4 kHz` | `8 kHz` | Treble shelf corner frequency |
| `Reset Flat (0 dB)` | — | — | One tap returns **all four** settings to their factory defaults and refreshes every row on screen immediately: `Bass` and `Treble` to `0.0 dB`, `Mode` to `Adaptive` and `Treble Freq` to `8 kHz`. The equalizer is then off |

- **The Settings row summary.** When both bands are at `0.0 dB`, the `EQ` row on the main Settings list reads `Off`, whatever `Mode` and `Treble Freq` are set to. Otherwise it always shows both bands, using the initials of `Bass` and `Treble`: for example `B+3 T0` for a Bass-only boost or `B0 T-1.5` for a Treble-only cut.
- **Stepping order.** Each press of Select on `Bass` or `Treble` moves up through `+1.5 dB` … `+9.0 dB`, then continues at `-6.0 dB` and climbs back to `0.0 dB`.
- **Mode.** `Adaptive` keeps vocals and midrange at full volume on quiet and moderate passages and dynamically backs off the bass boost only when peaks approach `0 dBFS`, so a big bass setting does not turn loud tracks into distortion. `130 Hz` and `200 Hz` are classic fixed shelves if you prefer a constant curve.
- **Clean by design.** The filters use 64-bit math with noise-shaped fraction saving, so there is no hiss or idle whine from bass boost, and the headroom is calculated so the output cannot clip.
- **Everywhere.** The equalizer works on both the 3.5 mm headphone jack and the 30-pin Dock Line Out.

> [!TIP]
> A gentle `Bass` of `+3.0 dB` in `Adaptive` mode is a good starting point for small earphones.

### 5.2 Headphone Jack Mode (optional, not in the default build)

Left out of the default build. Add it when flashing:

```sh
.venv/bin/python scripts/pixo_flasher.py --partition /dev/diskNs2 --add jack_resume
```

An iPod flashed this way needs `--add jack_resume` on every later flash, or the row disappears again (the saved choice is kept). `Settings → Jack Mode` then appears after `Sound Check`; press Select to cycle.

| Value | Behavior |
| --- | --- |
| `Pause` (factory default) | Apple's behavior: unplugging pauses; you resume manually |
| `Resume` | Unplugging pauses; plugging back in resumes **only if the unplug caused the pause** |
| `Off` | Unplugging is ignored: music keeps playing. Meant for a worn 3.5 mm jack or a dock |

- `Resume` never overrides a manual pause: if you paused the song yourself before unplugging, plugging in again leaves it paused.
- Unplugging is debounced for `60 ms` and plugging in for `280 ms`, so a worn contact does not flap.

## Chapter 6: Battery, Reset Behavior and System Reliability

### 6.1 Precision Battery Percentage (Header and About)

Apple's battery icon only shows a fill level. Pixo OS 1.4.1 Plus can show a number.

**Header readout:** `Settings → Battery %` — `On` / `Off` (factory default `Off`). When `On`, the top-right status area shows the live battery percentage from `0%` to `100%` paired right-aligned with its status icon (never blanking the icon):

- **On battery:** `XX%` paired with a mini Pixo-styled battery icon. The percentage never bounces upward when backlight or drive load drops.
- **Charging (`1%–99%`):** `XX%` paired with a lightning bolt across USB wall charger, computer USB, or FireWire power; it holds at `99%` during the final top-off.
- **Charged (`100%`):** `100%` paired with a classic 2-prong power plug icon at the moment charging finishes.
- **True 1% resolution:** the iPod smoothly interpolates live voltage along Apple's calibrated iPod mini Li-Ion discharge curve, with EMA smoothing, FireWire + USB power detection, and hard-drive spin-up blanking.

> [!NOTE]
> **Why can it hold at `99%` with a `[Bolt]`?** Many modern 5 V USB wall bricks do not enumerate with the iPod, which keeps the Mini 2G's `LTC4055` charger in `100 mA` low-power mode (`HPWR` low) with a proportionally slowed termination timer. `99%` + `[Bolt]` then means the cell has reached its `4.20 V` float voltage and is waiting for the charger's `/CHRG` timer to end. Enumerated computer USB ports, `12 V` FireWire bricks, and Apple-style `D+/D-`-biased USB-A adapters assert high-power mode and move cleanly to `100%` + `[Plug]`.

**About screen:** `Settings → About` can show a live `Battery` row right below `Available`. The iPod hides it automatically when it would only repeat what the header already shows:

| Situation | `Battery` row in `About` |
| --- | --- |
| `Settings → Battery %` is `Off` | **Shown** right below `Available` (with live 1% updates across battery and external power) |
| `Settings → Battery %` is `On` | **Hidden automatically** across all power states, with no blank gap, because `XX%` plus the battery / lightning-bolt / power-plug icon is already visible in the top-right status bar |

### 6.2 Reset All Settings Behavior

**Navigation:** `Settings → Reset All Settings`, then choose `Reset` (or `Cancel`).

- Restores every setting to its factory default, including the new ones: `Artist Albums` returns to `Title`, `Now Playing` to `3 Lines`, `Text Speed` to `Normal`, `EQ` to flat, `Battery %` to `Off`, and `Compilations`, `Hold Menu`, `On-The-Go` and every `Music Menu` row to `On`.
- Your music, playlists, play counts and bookmarks are never touched.
- `Reset Main Menu` is separate: it only restores the Main Menu layout.

### 6.3 Under-the-Hood Display and Input Reliability

A few improvements work silently in the background.

- **Tear-free display.** Every update of the monochrome screen is serialized, so sleep, wake and alarms can no longer draw over each other and leave garbled lines.
- **Click Wheel recovery.** If the wheel's event queue is ever overloaded, the iPod discards stale wheel events instead of replaying phantom spins or stalling.
- **Instant playlist refresh.** The playlist cache skips empty slots, so lists update quickly after changes.
- **Fast list indexing.** Large Albums and Songs lists are indexed without delay, which makes the quick-scroll overlay ([4.1](#41-accelerated-az-quick-scroll)) responsive.

---

## Chapter 7: Quick-Reference Appendix

### 7.1 Complete Button and Hold-Gesture Cheat Sheet

| Context | Click Select | Hold Select | Click MENU | Hold MENU | Wheel | `\|<<` / `>>\|` | Play/Pause |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **Any menu or list** | Choose row | — | Back; from a `Browse` detour, returns to your original list and row in one step | Main Menu (clears an active `Browse` detour); on Main Menu, toggles LCD backlight `On`/`Off` | Scroll (fast spin = A–Z overlay on long alphabetical lists) | — | Click: play / pause; hold: sleep |
| **Song row** | Play from here | `Options`: `Play Next`, `Play Last`, `Browse Album`, `Browse Artist`, `Add to On-The-Go` (`Remove from On-The-Go` instead on rows inside the On-The-Go playlist) | Back (or the one-step `Browse` return) | Main Menu | Scroll | — | Click: play / pause; hold: sleep |
| **Album row** | Open album | `Options`: `Play Album Next`, `Play Album Last`, `Browse Artist`, `Add to On-The-Go` (albums never offer `Remove`) | Back (or the one-step `Browse` return) | Main Menu | Scroll | — | Click: play / pause; hold: sleep |
| **Playlist row** (`Music → Playlists`) | Open playlist | `Options`: `Play Next`, `Play Last`, `Add to On-The-Go` (2-row `Play Next` / `Play Last` on a populated `On-The-Go`; ignored if empty) | Back | Main Menu | Scroll | — | Click: play / pause; hold: sleep |
| **Music Now Playing** | Scrub / rating (Apple's behavior) | `Now Playing`: `Queue`, `Browse Album`, `Browse Artist`, `Shuffle`, `Repeat`, `Add to On-The-Go` (hidden while playing On-The-Go itself) | Back | Main Menu | Volume | Short: previous / next; hold: rewind / fast-forward | Click: play / pause; hold: sleep |
| **Queue** | Jump to the row (the playing row returns to Now Playing) | `Queue Options`: `Move to Play Next`, `Remove from Queue`, `Clear Upcoming`, `Save to On-The-Go` | Back to Now Playing | Main Menu | Scroll | — | Click: play / pause; hold: sleep |

### 7.2 Complete Settings Menu Map (23 Rows in Exact On-Screen Order)

| # | Row on screen | Options / values | Factory default |
| ---: | --- | --- | --- |
| 1 | `About` | Information screen: version `1.4.1 Plus`; live `Battery` row (hidden while `Battery %` is `On`) | — |
| 2 | `Main Menu` | Switch Main Menu items on or off, including `Compilations`, `Queue` and `Search`; `Reset Main Menu` | Apple's items; the three new ones `Off` |
| 3 | `Music Menu` | Switch each row of the `Music` menu on or off | All `On` |
| 4 | `Shuffle` | `Off`, `Songs`, `Albums` | `Off` |
| 5 | `Repeat` | `Off`, `One`, `All` | `Off` |
| 6 | `Artist Albums` | `Title`, `Year+`, `Year-` | `Title` |
| 7 | `Compilations` | `On`, `Off` | `On` |
| 8 | `Hold Menu` | `On` (Hold MENU jumps to the Main Menu), `Off` (Apple's backlight toggle) | `On` |
| 9 | `On-The-Go` | `On`, `Off` (removes On-The-Go from the sheets and from `Playlists`) | `On` |
| 10 | `Backlight Timer` | `Off`, `2 Seconds`, `5 Seconds`, `10 Seconds`, `20 Seconds`, `Always On` | Apple's setting |
| 11 | `Now Playing` | `3 Lines`, `2 Lines` | `3 Lines` |
| 12 | `Text Speed` | `Normal`, `Slow`, `Fast`, `Faster`, `Off` | `Normal` |
| 13 | `Audiobooks` | `Slower`, `Normal`, `Faster` | `Normal` |
| 14 | `EQ` | `Bass`, `Treble`, `Mode`, `Treble Freq`, `Reset Flat (0 dB)` | `Off` (flat) |
| 15 | `Sound Check` | `On`, `Off` | Apple's setting |
| 16 | `Contrast` | Slider | Apple's setting |
| 17 | `Battery %` | `On`, `Off` | `Off` |
| 18 | `Clicker` | `Off`, `Speaker`, `Headphones`, `Both` | Apple's setting |
| 19 | `Date & Time` | `Set Time Zone`, `Set Date & Time`, `Time`, `Time in Title` | — |
| 20 | `Contacts` | `Sort`, `Display` | Apple's setting |
| 21 | `Language` | List of languages | — |
| 22 | `Legal` | Legal information | — |
| 23 | `Reset All Settings` | `Cancel`, `Reset` | — |
