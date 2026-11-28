#!/bin/sh
# Rebuilds docs/gallery.png (the gallery rendered on a PC from the real
# captures in docs/) and docs/time-screen.png (the "Heure" screen, simulated
# NTP and Flipper), with the firmware's own code. Needs gcc, Pillow,
# mkfs.fat, mtools.
set -e
cd "$(dirname "$0")"
R=.. S=../src F=../third_party/fatfs T=../tests
B=$(mktemp -d)
gcc -O1 -w -I$S -I$F -I$T -o $B/showcase $T/showcase_host.c $S/gallery.c $S/imgread.c \
    $S/gfx.c $S/font_flipper.c $S/ui_common.c $S/sounds.c $F/ff.c $F/ffunicode.c $T/host_disk.c $T/host_stubs.c
mkfs.fat -C -F 32 -i 12345678 $B/sd.img 65536 >/dev/null
mmd -i $B/sd.img ::/FlipperScreens ::/FlipperScreens/2026-11-27
mcopy -m -i $B/sd.img capture-desktop.png ::/FlipperScreens/2026-11-27/11-32-53.png
mcopy -m -i $B/sd.img capture-tv-remote.png ::/FlipperScreens/2026-11-27/13-23-40.png
mcopy -m -i $B/sd.img recording.gif ::/FlipperScreens/2026-11-27/15-15-43.gif
(cd $B && ./showcase)
python3 - "$B" <<'PY'
import sys
from PIL import Image
b = sys.argv[1]
ims = [Image.open(f"{b}/{n}.ppm") for n in ("list", "gif", "portrait")]
g = 12
out = Image.new("RGB", (3 * 480 + 2 * g, 480), (255, 255, 255))
for i, im in enumerate(ims):
    out.paste(im, (i * (480 + g), 0))
out.save("gallery.png", optimize=True)
PY
gcc -O1 -w -DCONFIG_NO_FATFS -I$S -I$T -o $B/timescreen $T/timescreen_host.c $S/timescreen.c $S/clock.c $S/tz.c \
    $S/time_offset.c $S/config.c $S/gfx.c $S/font_flipper.c $S/ui_common.c $S/sounds.c
(cd $B && ./timescreen >/dev/null)
python3 -c "from PIL import Image; Image.open('$B/ts_3_measured.ppm').save('time-screen.png', optimize=True)"
rm -rf $B
