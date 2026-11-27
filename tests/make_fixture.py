#!/usr/bin/env python3
"""Builds sd.img: a FAT32 image with the capture tree the gallery tests expect.
Needs Pillow, mkfs.fat and mtools. Deterministic (same bytes every run)."""
import os, struct, subprocess, zlib
from PIL import Image

OFF, ON = (0xFE, 0x8A, 0x2C), (0, 0, 0)

def pattern(w, h, k):
    return [[1 if ((x // 4) * (k + 1) + (y // 4) * 3) % 7 == 0 or x < 4 or y < 4 else 0
             for x in range(w)] for y in range(h)]

def png_stored(path, w, h, k):
    """1-bit palette PNG, deflate 'stored' blocks: what the Presto writes."""
    raw = b"".join(b"\0" + bytes(
        sum(bit << (7 - i) for i, bit in enumerate(row[x:x + 8])) for x in range(0, w, 8))
        for row in pattern(w, h, k))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 1, 3, 0, 0, 0))
    data += chunk(b"PLTE", bytes(OFF + ON)) + chunk(b"IDAT", zlib.compress(raw, 0)) + chunk(b"IEND", b"")
    open(path, "wb").write(data)

def img(w, h, k):
    im = Image.new("P", (w, h)); im.putpalette(list(OFF + ON) + [0] * 762)
    for y, row in enumerate(pattern(w, h, k)):
        for x, b in enumerate(row):
            if b: im.putpixel((x, y), 1)
    return im

os.makedirs("fixture/2026-11-28", exist_ok=True); os.makedirs("fixture/2026-11-27", exist_ok=True)
png_stored("fixture/2026-11-28/10-00-00.png", 512, 256, 0)
png_stored("fixture/2026-11-27/23-59-59.png", 256, 512, 1)  # portrait
png_stored("fixture/2026-11-27/23-59-58.png", 512, 256, 2)
for i in range(10): png_stored(f"fixture/2026-11-27/02-00-{i:02d}.png", 512, 256, 3 + i)
frames = [img(512, 256, k) for k in range(4)]
frames[0].save("fixture/2026-11-27/01-30-00.gif", save_all=True, append_images=frames[1:], duration=[100, 150, 20, 300], loop=0)
img(512, 256, 5).save("fixture/2026-11-27/00-00-00.png", optimize=False, compress_level=6)  # compressed: refused

if os.path.exists("sd.img"): os.remove("sd.img")
subprocess.run(["mkfs.fat", "-C", "-F", "32", "-i", "12345678", "sd.img", "65536"], check=True, capture_output=True)
subprocess.run(["mmd", "-i", "sd.img", "::/FlipperScreens"], check=True)
for d in sorted(os.listdir("fixture")):
    subprocess.run(["mmd", "-i", "sd.img", f"::/FlipperScreens/{d}"], check=True)
    for f in sorted(os.listdir(f"fixture/{d}")):
        subprocess.run(["mcopy", "-m", "-i", "sd.img", f"fixture/{d}/{f}", f"::/FlipperScreens/{d}/{f}"], check=True)
