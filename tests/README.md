# Tests on a PC

Nothing here runs on the Presto: these are C harnesses built with gcc, which
reuse the firmware sources with FatFs on a disk image (`sd.img`, created with
`mkfs.fat -F 32`, filled and read back with mtools). Results were checked
against PIL (Pillow) and the official protobuf codec.

**Regression check**: `./run.sh` builds every harness (into `build/`),
recreates `sd.img` with `make_fixture.py` (a fixed capture tree: "stored" PNGs,
a portrait one, an animated GIF, a compressed PNG that must be refused) and
prints a hash per rendered screen and per written file. Before a refactor:
`./run.sh > golden.txt`, after it: `./run.sh | diff golden.txt -`.
Needs gcc, Pillow, mkfs.fat and mtools. `host_stubs.c` and `pico/time.h`
stand in for USB and the SDK.

| File | Checks |
|---|---|
| `rpc_harness.c` + `rpc_test.py` | RPC encoding/decoding against the Flipper `.proto` files, split stream |
| `screenshot_host.c` + `host_disk.c` | dated paths, PNG read back by PIL |
| `gif1_roundtrip.c` | GIF encoder: noise, LZW resets, sub-rectangles, delays |
| `gifrec_host.c` | simulated animation, limits, rotation |
| `imgread_host.c` | PNG/GIF readers against PIL (filters, split IDAT, interlacing, disposal) |
| `gallery_host.c`, `gallery_delete_host.c` | navigation, playback, screen rendering, deletion |
| `tz_host.c` + `tz_test.py` | POSIX time zones against Python's zoneinfo (8 zones, 2024-2030, hourly) |
| `config_host.c` | `/presto-flipper.ini` parsing (BOM, comments, password with `#`) |
| `sntp_host.c` | SNTP replies: best sample, error bound, rejected replies |
| `time_offset_host.c` | Flipper offset bounds against a simulated Flipper (2000 runs) |
| `timescreen_host.c` | Heure screen rendering, simulated NTP and Flipper |

`rpc_test.py` needs the official `.proto` files, not included here: see the
first line of the script.
