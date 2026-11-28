#!/bin/sh
# Builds and runs the host harnesses, prints one line per result (hashes of
# rendered screens and written files). `./run.sh > golden.txt` before a
# refactor, then `./run.sh | diff golden.txt -` after it.
set -e
cd "$(dirname "$0")"
S=../src F=../third_party/fatfs B=build
mkdir -p $B
CC="gcc -O1 -w -I$S -I$F -I."
FAT="$F/ff.c $F/ffunicode.c host_disk.c host_stubs.c"
GFX="$S/gfx.c $S/font_flipper.c $S/ui_common.c $S/sounds.c"
$CC -o $B/rpc rpc_harness.c $S/rpc.c
$CC -o $B/gif1 gif1_roundtrip.c $S/gif1.c
$CC -o $B/gallery gallery_host.c $S/gallery.c $S/imgread.c $GFX $FAT
$CC -o $B/gallery_delete gallery_delete_host.c $S/gallery.c $S/imgread.c $GFX $FAT
$CC -o $B/shot screenshot_host.c $S/screenshot.c $S/png1.c $S/clock.c $S/tz.c $FAT
$CC -o $B/gifrec gifrec_host.c $S/gifrec.c $S/gif1.c $S/screenshot.c $S/png1.c $S/clock.c $S/tz.c $FAT
$CC -o $B/imgread imgread_host.c $S/imgread.c $FAT
$CC -o $B/tz tz_host.c $S/tz.c
$CC -DCONFIG_NO_FATFS -o $B/config config_host.c $S/config.c
$CC -o $B/sntp sntp_host.c $S/sntp.c
$CC -o $B/time_offset time_offset_host.c $S/time_offset.c
$CC -DCONFIG_NO_FATFS -o $B/timescreen timescreen_host.c $S/timescreen.c $S/clock.c $S/tz.c $S/time_offset.c \
    $S/config.c $S/gfx.c $S/font_flipper.c $S/ui_common.c $S/sounds.c

python3 make_fixture.py
h() { md5sum "$@" | cut -c1-12; }

echo "$(python3 tz_test.py $B/tz)"
echo "$($B/config)"
echo "$($B/sntp)"
echo "$($B/time_offset)"
(cd $B && echo "timescreen: $(./timescreen)" && for f in ts_*.ppm; do echo "timescreen $f: $(h $f)"; done; rm -f ts_*.ppm)
echo "rpc: $(cd $B && ./rpc | h -)"
echo "rpc stream: $(cd $B && ./rpc 0b0801aa01060a0468656c6c6f 3 | h -)"
for a in "64 32 1" "128 64 2" "300 7 3"; do echo "gif1 $a: $($B/gif1 $a | h -)"; done

cp sd.img $B/sd.img && (cd $B && ./gallery > gallery.out && for f in *.ppm; do echo "gallery $f: $(h $f)"; done; echo "gallery out: $(h gallery.out)"; rm -f *.ppm)
cp sd.img $B/sd.img && (cd $B && echo "gallery_delete: $(./gallery_delete | h -)")
cp sd.img $B/sd.img && (cd $B && ./shot | sed 's/^/shot: /' && mcopy -s -n -i sd.img ::/FlipperScreens shot_out >/dev/null 2>&1; find shot_out -type f | sort | while read f; do echo "shot file $f: $(h $f)"; done; rm -rf shot_out)
cp sd.img $B/sd.img && (cd $B && ./gifrec | grep -v "host time" | sed 's/^/gifrec: /' && mcopy -s -n -i sd.img ::/FlipperScreens rec_out >/dev/null 2>&1; find rec_out -name '*.gif' -newer ../make_fixture.py | sort | while read f; do echo "gifrec file $f: $(h $f)"; done; rm -rf rec_out)
cp sd.img $B/sd.img && (cd $B && ./imgread $(cd ../fixture && find . -type f | sed 's|^\./|/FlipperScreens/|' | sort) | h - | sed 's/^/imgread: /')
