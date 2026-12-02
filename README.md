# presto-flipper

C firmware (pico-sdk + BTstack) for the Pimoroni Presto. It connects over BLE
to a Flipper Zero, mirrors its screen ×3 and drives it from the touchscreen.
It works with the stock Flipper firmware: no app to install, it uses the same
channel as the official mobile app.

**Status: works on the hardware** (Presto + Flipper Zero on stock firmware):
pairing, mirror, keys, PNG screenshots, GIF recordings, gallery, battery
level, status LEDs, the SD card lent to a computer as a USB drive, NTP time
sync over Wi-Fi and setting the Flipper's clock from it.
The on-screen UI is in French.

<p align="center">
  <img src="docs/recording.gif" width="512" alt="Animated GIF recorded by the Presto: the Flipper's desktop animation"><br>
  <em>A GIF recorded by the Presto from the Flipper's screen (×4, real frame delays)</em>
</p>
<p align="center">
  <img src="docs/capture-desktop.png" height="256" alt="PNG screenshot of the Flipper desktop">
  <img src="docs/capture-tv-remote.png" height="256" alt="PNG screenshot of the Flipper TV remote, in portrait">
  <br><em>PNG screenshots taken by the Presto, landscape and portrait</em>
</p>

## Build

```sh
export PICO_SDK_PATH=~/pico-sdk          # pico-sdk >= 2.3.0 (tested: 2.3.1, BTstack v1.8.2)
git -C $PICO_SDK_PATH submodule update --init lib/btstack lib/cyw43-driver lib/tinyusb lib/lwip
cmake -B build && cmake --build build -j
# build/presto_flipper.uf2 -> Presto in BOOTSEL mode
```

The project also opens as is in VS Code with the official Raspberry Pi Pico
extension (`.vscode/`). Logs go to USB CDC (`printf`). The UART is not usable:
GPIO1 is D0 of the display.

## Usage

1. On the Flipper: Settings > Bluetooth > ON, with no phone connected.
   It accepts only one connection.
2. The Presto lists the Flipper devices in range. Tap one.
3. The Flipper shows a 6-digit passkey. Type it on the Presto.
   The keys are stored in flash: next time, it reconnects automatically.
4. Remote screen: D-pad and OK, RETOUR (Back), brightness −/+, BIP, Clic, Déco.
   - BIP makes the Flipper beep, vibrate and blink (`PlayAudiovisualAlert`).
   - Clic toggles a buzzer click on the Presto for each key press (orange = on).
   - Déco. disconnects without automatic reconnection.
5. **Screenshot**: tap the Flipper image to save a PNG on the Presto's microSD.
6. **Video**: a long press (0.6 s) on the image starts a GIF recording, a tap stops it.
7. **Gallery** (Galerie): button on the scan screen, or at the bottom of the remote
   screen. It shows the screenshots and videos on the card.
8. **Time** (Heure): button on the scan screen, or a long press (0.8 s) on the
   clock of the remote screen's status bar. NTP sync and the Flipper's clock,
   see below.
9. **Gamepad** (BLE HID, e.g. a ShanWan Q36 in mode D), see below.

## Gamepad (BLE)

*New, not yet tested on the board.*

- **Keys** on the remote screen: D-pad (or left stick) = Flipper arrows,
  A = OK, B = Back, with the same Long/Repeat timings as the touch keys.
  Start = PNG screenshot (or stops a GIF recording), Select = GIF on/off.
  Labels are Nintendo's: A is the right face button, B the bottom one.
- **Pairing**: only while the scan screen is shown (tap Déco. on the remote
  screen to get there without reconnecting). Turn the pad on in pairing mode:
  it is paired in Just Works and bonded, the scan screen shows
  `Manette : <name>`. Later, a bonded pad is reconnected from any screen when
  it is turned on (slow background scan, ~10 % of the radio time).
- Any other pad that asks for a new pairing outside the scan screen is
  refused. "Oublier l'appairage" forgets the Flipper and the pad.
- The status bar shows `Manette` while it is connected. The Q36 has a media
  mode (Home toggles it) where it sends no buttons: the Presto says so.
- Both links share the radio and BTstack: one scanner and one connection
  being created at a time (`src/ble_scan.c`); the Flipper's security settings
  (keyboard only, MITM) still give Just Works with a pad that has no display
  nor keys.

## Status bar and LEDs

- **Status bar**: time, Flipper battery (`Bat 87%`, `+` while charging), brightness.
  - the battery comes from the RPC `property_get` with the key `pwrinfo.charge`
    (firmware categories: `devinfo`, `pwrinfo`, `pwrdebug`), on connection then every 30 s.
- **LEDs**: the 7 SK6812 behind the screen (GPIO33, PIO `ws2812`) show the state,
  with an intensity that follows the screen brightness.

| State | Colour |
|---|---|
| Scanning | breathing blue |
| Connecting | blinking blue |
| Passkey | blinking orange |
| Connected | steady green |
| GIF recording | pulsing red |
| Card lent over USB | purple |
| Screenshot | white flash |

## Time: NTP sync and the Flipper's clock

![The Heure screen: Presto clock from NTP, Flipper 37 s late](docs/time-screen.png)

*Rendered on a PC with a simulated network and Flipper (`docs/make_screens.sh`).*

- **Clock sources**: without a sync, the Presto takes the Flipper's time at each
  connection, as before. After an NTP sync, the Presto's clock wins: the
  Flipper's time is only compared with it, and can be corrected by hand.
  The clock (file names, status bar) is lost on reset.
- **Settings file**: `/presto-flipper.ini` at the root of the microSD card,
  see [`presto-flipper.ini.example`](presto-flipper.ini.example) (Wi-Fi
  network, NTP server, time zone as a POSIX TZ string). Edit it from the
  computer with the gallery's USB mode. Without it (or without `wifi_ssid`),
  "Synchroniser" is greyed out. Lines without `key = value` are counted and
  shown in red on the screen. The password is stored in clear on the card.
  `wifi_country` is read at boot only; the rest when the screen opens.
- **Synchroniser** (sync, by hand, optional): joins the Wi-Fi network, sends 4
  SNTP requests 250 ms apart and keeps the reply with the shortest round trip
  (a delayed packet mostly lengthens its own round trip). The error is at most
  half that round trip, typically ±5 to ±30 ms. Wi-Fi is then switched off: the
  CYW43 shares its radio between Wi-Fi and BLE, and the mirror would slow down.
  Each failure has its own message (network not found, password refused, no
  DHCP, DNS, no NTP reply).
- **Mesurer** (measure, needs a sync and a connected Flipper): the Flipper only
  gives whole seconds, so the Presto asks for its time back to back for 2.2 s
  (~60 requests). Each reply bounds the offset (the Flipper read S somewhere
  between our send and our receive), and the intersection of all of them pins
  it to about one BLE round trip around the Flipper's second changes. Shown
  as e.g. `Écart -37,24 s ± 47 ms`: measurement bound + NTP error + timer drift
  since the sync (~30 ppm).
- **Régler le Flipper** (set, after a measurement, two taps within 3 s): sends
  `SetDateTimeRequest` with second N half a round trip before the Presto's
  second N starts, so that the Flipper's second changes line up with ours,
  then measures again and shows `Écart restant` (offset left). The Flipper
  writes the date to its RTC without any check, so the Presto validates it
  first.
- **Measured on the board**: NTP sync ±11 ms; a Flipper found at `+0,22 s ±
  42 ms` (BLE round trip 37 ms) was left at `+0,01 s ± 67 ms` after
  "Régler" (round trip 57 ms that time). The bound follows the BLE round trip.
- The official Flipper mobile app also sets the Flipper's time when it
  connects; this is for a Flipper that never meets the app. Its RTC (32 kHz
  crystal) drifts by roughly 1 to 2 s a day.

## SD card on the computer (USB)

- **Lend the card**: USB button in the gallery. It shows up on the Mac as a
  "Presto microSD" drive (USB Mass Storage).
- **Exclusive access**: while it is lent, the Presto does not touch it.
  Screenshots are refused with a message, and the gallery shows a dedicated screen.
- **Get it back**: eject it in the Finder and the Presto takes it back by itself.
  It can also be taken back without ejecting, after confirmation, at the risk of
  damaging the file system if the computer was writing.
- **Implementation**:
  - TinyUSB with our own descriptors (`usb_desc.c`): CDC (console) + Raspberry Pi
    reset interface + MSC;
  - same VID/PID (2E8A:0009) and strings as the SDK's stdio device, so picotool,
    the 1200-baud reset and `sdxfer` still find it;
  - `pico_stdio_usb` still initialises TinyUSB and runs `tud_task()` in the background;
  - capacity read from the card's CSD register (CMD9);
  - multi-block reads and writes (CMD18/CMD25) in 4 KiB chunks, SPI at 25 MHz,
    and the next 4 KiB is read from the card while the previous one goes out over USB;
  - on the "absent" → "present" transition, the first TEST UNIT READY returns
    UNIT ATTENTION (medium changed), so the host re-reads and mounts the card;
  - the gallery's USB screen shows the card size, KiB read and written and the
    errors, refreshed every 0.5 s.
- **macOS and large FAT32 cards**: before mounting, macOS (FSKit msdos) reads the
  whole FAT, with a 20 s timeout. At USB full speed (12 Mbit/s) we measure about
  650 KB/s behind a hub. A 64 GB card formatted with 16 KiB clusters has a FAT of
  about 15 MB, about 23 s: it does not mount. Formatted with 64 KiB clusters
  (`sudo newfs_msdos -F 32 -c 128 -v PRESTO /dev/rdiskNs1`), the FAT drops to
  about 4 MB and mounting takes about 6 s.

## Screenshots

| Case | File |
|---|---|
| Clock set | `/FlipperScreens/YYYY-MM-DD/HH-MM-SS.png` (suffix `-2`, `-3`… for several per second) |
| Clock never set | `/FlipperScreens/sans-date/capture-NNNN.png` |

- **Image**: 512×256 (×4, sharper than scaling in a viewer), or 256×512 when the
  Flipper app is in portrait. 1-bit PNG with an orange and black palette, about
  16 KB, uncompressed.
- **Feedback**: shutter sound, white flash of the image, file path shown 4 s in
  the status bar. Errors are shown there in red.
- **Time**: the Presto has no battery-backed clock.
  - On each connection it asks the Flipper for the time (RPC `GetDateTime`, local
    time of its RTC) and keeps it running with its timer.
  - It is used for file names, FAT dates and the status bar.
  - It is lost on reset, until the next connection.
- **SD card**: FAT16, FAT32 or exFAT (FatFs R0.16), over SPI at 25 MHz.
  - It can be inserted or removed at any time: the file system is remounted when
    a write fails.

## Videos (animated GIF)

- **Controls**: long press on the image to start, tap to stop.
  - a red bar under the image fills during the press: recording starts when it
    is full (0.6 s);
  - releasing earlier takes a PNG screenshot;
  - after a screenshot or a start, taps on the image are ignored for 0.8 s (no bursts).
- **While recording**: red frame around the screen, `REC 0:12 / 2:00  64 Ko  3 perdues`
  (KB, lost frames) in the status bar, start and stop sounds.
- **Lost frames**: number of different frames overwritten before they could be
  encoded (the most recent one is always kept).
  - reset at each recording and repeated in the end message;
  - only counts losses on the Presto side: the Flipper also skips frames when the
    link is busy, but the RPC frame has no sequence number to detect it.
- **File**: `/FlipperScreens/YYYY-MM-DD/HH-MM-SS.gif`, next to the screenshots.
  Loops, 512×256 (×4), or 256×512 in portrait.
- **Automatic stop** in four cases:
  - 2 min (`GIFREC_MAX_MS`);
  - 16 MB (`GIFREC_MAX_BYTES`);
  - landscape/portrait rotation (a GIF canvas has a fixed size);
  - BLE link lost. The file is then closed properly.
- **Frames**: each frame received from the Flipper becomes a GIF image.
  - it stays on screen until the next one; delays are computed on the total
    time so they do not drift (10 ms granularity, 20 ms minimum);
  - only the rectangle that changed is encoded;
  - identical frames are skipped.
- **Size**: about 5 KB/s for a typical animation (test: 14.5 s, 201 images,
  76 KB), so 2 min ≈ 0.6 MB.
  - an `f_sync` every 5 s limits the loss on power cut: only the end of the file
    is missing.
- **Format**: GIF rather than APNG (it would need a real deflate), WebP (encoder
  too heavy) or SVG (one rectangle per pixel).
  - the encoder (`gif1.c`) runs LZW on a direct child table (2 symbols, no
    hashing, 16 KB of RAM).

## Gallery

![The gallery: file list, GIF playback, portrait capture](docs/gallery.png)

*Rendered on a PC by the firmware's own gallery code, from the captures above
(`docs/make_screens.sh`).*

- **Navigation**: dated folders, then files, newest first, 6 per page.
  - a single folder opens directly;
  - beyond 128 files, the list is truncated and the counter shows `+`.
- **Viewer**: the image is shown in the same frame as the mirrored screen (×3,
  or ×1.5 in portrait), with the file's colours.
  - Préc. and Suiv. (previous / next, the list wraps), Lecture/Pause and Début
    (play/pause, restart) for GIFs, Retour (back);
  - Supprimer (delete) asks for confirmation: a second tap within 3 s. An emptied
    folder is deleted too.
- **GIF playback**: loops, at the file's delays (0-1 cs read as 10 cs, like browsers).
  - if decoding falls more than 0.5 s behind, playback resyncs rather than speeding up.
- **Accepted files** (`imgread.c`, streaming, no allocation, 512×512 max):
  - our PNGs, and any 1-bit grey or palette PNG with "stored" deflate blocks.
    The 5 filters are supported. A compressed PNG is refused with a message;
  - GIF87a/89a: sub-rectangles, interlacing, transparency, disposal 2. Index 0
    gives colour 0, any other index colour 1 (meant for 2-colour images).
- **BLE link**: it keeps running in the background.
  - leaving the gallery returns to the screen that matches the link state;
  - only a passkey pairing interrupts the gallery, since the code must be typed;
  - the gallery is refused while recording.

## Touch, keys and diagnostics

- **Touch** is debounced: a contact counts after 20 ms, a release after 40 ms.
  A single dropout in the middle of a press is ignored.
- **Keys** reproduce the Flipper's input service (`applications/services/input/input.c`):
  - `Press` on contact;
  - `Long` after 300 ms, then `Repeat` every 150 ms;
  - on release, `Short` (only if the press did not become long), then `Release`.
- **BOOT button**: not used as a trigger. It doubles as a user button on GPIO46,
  but it pulls the flash CS and can disturb execution from XIP.
- **Diagnostics** (off by default): a long press (0.8 s) on the status bar of the
  remote screen, anywhere but on the clock, toggles them. The setting is saved.
  (A long press on the clock opens the Heure screen.)
  - when on, after each key the status bar shows for 3 s what was sent to the
    Flipper, with the MTU, e.g. `OK PSR ack 3/3 cr 958 q0 g3`;
  - events: P = Press, S = Short, L = Long, r = Repeat, R = Release;
  - `ack`: OK replies from the Flipper over events sent; `cr`: BLE send credit;
    `q`: bytes queued; `g`: touch bounces filtered;
  - in red: an RPC error, lost messages or a stalled flow control;
  - per-key and per-credit USB logs are only printed in diagnostic mode;
  - if the Flipper announces no new credit 1.5 s after ours dropped to 0 with
    data queued, the firmware assumes its buffer is empty (safety net, counted
    as "bloc").

## Protocol (read from flipperzero-firmware and flipperzero-protobuf)

| Item | Value |
|---|---|
| Advertising | 16-bit UUID `0x3080 \| colour`, name `Flipper xxx` |
| Serial service | `8fe5b3d5-2e7f-4a98-2a48-7acc60fe0000` |
| TX (Flipper → us) | `19ed82ae-ed21-4c9d-4145-228e61fe0000`, **indications**, ≤ MTU−3 per packet |
| RX (us → Flipper) | `…62fe0000`, write / write without response |
| Flow control | `…63fe0000`, notify, **big-endian** uint32 = bytes allowed |
| RPC state | `…64fe0000`, notify, ≠ 0 = RPC session open |
| Security | authenticated link required (MITM). The Flipper is `DISPLAY_ONLY`, we are `KEYBOARD_ONLY`. SC optional, bonding |
| MTU | up to 414 on the Flipper side. BTstack is configured for 517, so 414 is negotiated |
| RPC | `PB_Main` prefixed by its varint length. The Flipper opens the session at the end of pairing or re-encryption |
| Time | `GetDateTimeRequest` (field 35) / response (36), `SetDateTimeRequest` (37): local time, whole seconds, weekday 1 = Monday |

- **Send credit**: the Flipper re-notifies its buffer (1024 bytes) only when our
  credit is **exactly** 0. The RX stream is therefore split, in the middle of a
  protobuf message if needed (`tx_pump`).
- **Screen frame** (`gui_screen_frame`, field 22): 1024 bytes in u8g2 page layout.
  Pixel (x, y) is `buf[x + (y/8)*128] >> (y%8) & 1`.
  The orientation follows `canvas_set_orientation`: R0, R2 (flip), R3 (vertical),
  R1 (vertical flip), checked on a real Flipper.

### Mirroring the buzzer: impossible with the stock firmware

The RPC exposes nothing about the speaker: neither `flipper.proto` nor `rpc_*.c`
has a sound message, only `PlayAudiovisualAlert` in the other direction.
The Presto's piezo (GPIO43) is therefore used for local feedback: click,
connection, disconnection and error sounds. A real mirror would need a modified
Flipper firmware, for instance publishing the `furi_hal_speaker_start/stop`
calls in a new RPC message.

## Hardware (Presto)

| Function | Pins |
|---|---|
| ST7701 RGB display | D0..D17 = GPIO1..18, HSYNC 19, VSYNC 20, DE 21, DOTCLK 22. 9-bit SPI init on SPI1 (CLK 26, DAT 27, CS 28) |
| Backlight | GPIO45, 32 kHz PWM (wrap 6200) on the AP3031 CTRL pin, same curve as Pimoroni |
| Touch | FT6236 on I2C1 (SDA 30, SCL 31), address 0x48, INT on GPIO32 |
| Buzzer | GPIO43, PWM |
| microSD | SPI0: SCK 34, MOSI 35, MISO 36, CS 39; DAT1/DAT2 (37, 38) pulled high |
| CYW43 | pins defined by the board header |
| Resets | display GPIO44 (pulsed at boot), touch GPIO42 (held high) |

- The pins come from `pimoroni_presto.h`, the board header **shipped with the
  pico-sdk since 2.3.0** (`PRESTO_*` macros).
- **150 MHz clock**: the RP2350's nominal speed and this header's default.
  Pimoroni's MicroPython header uses 200 MHz.

### Display choices

- **8-bit palette at 480×480**. The 230 KB framebuffer fits in SRAM, no PSRAM.
  It is the P8 path of Pimoroni's driver, ported to C (`display.c`).
- Refresh is about 35 Hz at 150 MHz: palette decoding needs the PIO clock
  divided by 8. It would be about 47 Hz at 200 MHz, which is not needed for the
  Flipper's screen.
- **No double buffering** (two framebuffers do not fit in SRAM). To avoid tearing,
  `display_wait_scan_outside()` waits until the scanout has left the band about to
  change, which is then redrawn in about 1 ms (each source row is computed once and
  copied to its screen rows). Each pixel is written once, with its final colour,
  so there is no flicker either.
- **Core 1 only runs code from RAM** after init: the two PIO ISRs and a `wfe` loop.
  The disassembly confirms it: no call outside RAM.
  Hence `PICO_FLASH_ASSUME_CORE1_SAFE=1`, and no multicore lockout.
  Pimoroni's lockout handling uses magic values that pico-sdk 2.2 and later no
  longer use.
- BTstack, lwIP and the UI run in the async context
  (`pico_cyw43_arch_lwip_threadsafe_background`), on a 10 ms timer. lwIP (UDP,
  DHCP, DNS, no TCP) is only used during an NTP sync.
- **Fonts**: the two text fonts of the Flipper's UI (helvB08 and HaxrCorp 4089),
  scaled ×3 and ×2, generated by `tools/genfont_flipper.py`. HaxrCorp has no
  accented letters: the generator composes the French ones.

## Files

| File | Role |
|---|---|
| `src/display.c` | ST7701 scanout (PIO1 + 4 DMA), palette, backlight |
| `src/flipper_ble.c` | scan, connection, SM (passkey), GATT discovery, TX credit |
| `src/gamepad_ble.c` | BLE HID gamepad (hids_host, report map parser), from presto-gnw |
| `src/ble_scan.c` | scanner and connection slot shared by the Flipper and the gamepad |
| `src/rpc.c` | minimal protobuf codec, no allocation, stream reassembly |
| `src/ui.c` | screens, buttons, frame rendering, key timings |
| `src/screenshot.c`, `src/png1.c` | 1-bit PNG without allocation, dated folders |
| `src/gifrec.c`, `src/gif1.c` | GIF recording (changed rectangles, real delays, limits) |
| `src/gallery.c`, `src/imgread.c` | gallery: lists, viewer, streaming PNG/GIF readers |
| `src/ui_common.h`, `src/ui_common.c` | palette, geometry and widgets shared by `ui.c` and `gallery.c`: buttons, list rows, tear-free scaled blit |
| `src/util.h` | wrap-safe millisecond deadlines, two-tap confirmation, `pixel_fn_t` / `write_fn_t` types |
| `src/flipper_frame.h` | Flipper frame: logical pixel per orientation, size, scaled source |
| `src/leds.c`, `src/ws2812.pio` | status LEDs |
| `src/usb_desc.c`, `src/usb_disk.c`, `src/tusb_config.h` | composite USB, card lent as mass storage |
| `src/sd_spi.c`, `src/sd_spi.h` | FatFs disk I/O for the microSD over SPI |
| `src/clock.c`, `src/tz.c` | clock (from the Flipper or NTP, in ms), POSIX time zones |
| `src/config.c` | `/presto-flipper.ini` |
| `src/wifi_ntp.c`, `src/sntp.c`, `src/lwipopts.h` | Wi-Fi + SNTP (lwIP), sample selection |
| `src/timescreen.c`, `src/time_offset.c` | Heure screen, Flipper offset bounds, setting its clock |
| `src/sounds.c` | buzzer sounds |
| `src/font_flipper.c` | generated fonts |
| `third_party/fatfs` | FatFs R0.16 p2 (ChaN licence, BSD-style) |
| `src/touch.c`, `src/buzzer.c`, `src/settings.c` (BTstack TLV) | |
| `docs/make_screens.sh`, `tests/showcase_host.c` | regenerate `docs/gallery.png` from the captures in `docs/` |
| `tools/genfont_flipper.py` | Flipper fonts (helvB08, HaxrCorp 4089 + composed accents) → `src/font_flipper.c`; licences in `tools/fonts/LICENSE-fonts.md` |

## Tests on a PC

`tests/run.sh` builds the harnesses (RPC codec, PNG and GIF encoders, readers,
gallery and Heure screen rendered on the PC, time zones against Python's
zoneinfo, settings file, SNTP, Flipper offset against a simulated Flipper), recreates a reproducible FAT32 SD image and prints a
hash per rendered screen and per written file, to check that a refactor changes
nothing. See `tests/README.md`.

## Licence

GPL-3.0-or-later (`LICENSE`), with an additional permission to link with
BTstack and the cyw43-driver, whose non-commercial licences are not
GPL-compatible (`LICENSE-EXCEPTION.md`). The display driver ported from Pimoroni
(MIT), the ws2812 PIO program (BSD-3-Clause), FatFs and the Flipper fonts (X11,
CC BY-SA 3.0) keep their own licences: see `THIRD_PARTY_NOTICES.md`.

Versions published before 27 Nov 2026 (up to commit `81229fd`) were under the
MIT licence.

Independent project, not affiliated with Flipper Devices, Pimoroni or Raspberry Pi.
