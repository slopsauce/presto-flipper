# Third-party notices

The firmware code is under GPL-3.0-or-later (see `LICENSE` and
`LICENSE-EXCEPTION.md`). Some files come from, or are derived from, other
projects and keep their licence. The code ones (MIT, BSD) are GPL-compatible;
the font data (CC BY-SA 3.0) is covered by the permission in
`LICENSE-EXCEPTION.md`:

| Files | Origin | Licence |
|---|---|---|
| `src/display.c`, `src/st7701_palette.pio`, `src/st7701_parallel.pio`, `src/st7701_timing.pio` | C port / copies of the ST7701 driver of [pimoroni/presto](https://github.com/pimoroni/presto) (`drivers/st7701`), palette idea by Dmitry GR | MIT, Pimoroni Ltd (text below) |
| `src/ws2812.pio` | [raspberrypi/pico-examples](https://github.com/raspberrypi/pico-examples), `pio/ws2812` | BSD-3-Clause, Raspberry Pi (text below) |
| `third_party/fatfs/` | FatFs R0.16 p2, ChaN | FatFs licence (1-clause BSD style), `third_party/fatfs/LICENSE.txt` |
| `tools/fonts/helvB08.bdf`, `tools/fonts/haxrcorp4089.ttf`, `src/font_flipper.c` | the Flipper Zero UI fonts, via [u8g2](https://github.com/olikraus/u8g2) | X11 (Adobe/DEC) and CC BY-SA 3.0, `tools/fonts/LICENSE-fonts.md` |

Not in this repository, but linked into the firmware by the pico-sdk: pico-sdk
(BSD-3-Clause), TinyUSB (MIT), lwIP (BSD-3-Clause, `lib/lwip/COPYING`),
cyw43-driver and BTstack, under their own
licences (see `lib/cyw43-driver/LICENSE` and `lib/btstack/LICENSE` in the
pico-sdk). BTstack and the cyw43-driver forbid commercial use, which the GPL
does not allow on its own: `LICENSE-EXCEPTION.md` grants the permission to
combine them. Anyone distributing a built `.uf2` must follow their terms.

The Flipper Zero RPC and BLE serial protocol are implemented from scratch
(`src/rpc.c`, `src/flipper_ble.c`), from reading the public
flipperzero-firmware and flipperzero-protobuf sources; no code is copied from
them. The PC test `tests/rpc_test.py` compiles the official `.proto` files,
which are not included here.

## pimoroni/presto (MIT)

```
MIT License

Copyright (c) 2024 Pimoroni Ltd

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## raspberrypi/pico-examples (BSD-3-Clause)

```
Copyright 2020 (c) 2020 Raspberry Pi (Trading) Ltd.

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
   disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
   disclaimer in the documentation and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
