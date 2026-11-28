#!/usr/bin/env python3
"""Generates src/font_flipper.c: the two text fonts of the Flipper Zero UI.

- helvB08 (Flipper "FontPrimary"): Adobe Helvetica Bold 11 px, X11 BDF.
  Copyright Adobe Systems / Digital Equipment Corporation, X11 licence
  (see tools/fonts/LICENSE-fonts.md). Latin-1 accents come from the BDF.
- HaxrCorp 4089 (Flipper "FontSecondary"): pixel TTF by sahwar (2009),
  CC BY-SA 3.0. It has no French accents: they are composed here from the
  base letter and small marks. The composed glyphs are a CC BY-SA adaptation.

Output glyphs are 1-bit, proportional, BDF-style metrics:
  adv = advance, w/h = bitmap size, xo = left offset, yo = bottom of the bitmap
  relative to the baseline (negative below), rows packed MSB first.

Usage: tools/genfont_flipper.py > src/font_flipper.c   (needs Pillow)
"""
import os
import sys

from PIL import ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
CHARSET = [chr(c) for c in range(0x20, 0x7F)] + list("àâäçéèêëîïôöùûüÀÂÇÉÈÊÎÔÙÛ°±")


def parse_bdf(path):
    glyphs, cur, rows = {}, None, None
    ascent = descent = 0
    for line in open(path, encoding="latin-1"):
        p = line.split()
        if not p:
            continue
        k = p[0]
        if k == "FONT_ASCENT":
            ascent = int(p[1])
        elif k == "FONT_DESCENT":
            descent = int(p[1])
        elif k == "ENCODING":
            cur = {"cp": int(p[1])}
        elif k == "DWIDTH":
            cur["adv"] = int(p[1])
        elif k == "BBX":
            cur["w"], cur["h"], cur["xo"], cur["yo"] = map(int, p[1:5])
        elif k == "BITMAP":
            rows = []
        elif k == "ENDCHAR":
            nbytes = (cur["w"] + 7) // 8
            bits = []
            for r in rows:
                v = int(r, 16)
                width = len(r) * 4
                bits.append([(v >> (width - 1 - x)) & 1 for x in range(cur["w"])])
            cur["bits"] = bits
            glyphs[cur["cp"]] = cur
            cur, rows = None, None
        elif rows is not None:
            rows.append(p[0])
    return ascent, descent, glyphs


def ttf_glyphs(path, size):
    f = ImageFont.truetype(path, size)
    ascent, descent = f.getmetrics()
    glyphs = {}
    for ch in CHARSET:
        cp = ord(ch)
        try:
            has = f.getmask(ch, mode="1").size[0] > 0 or ch == " "
        except Exception:
            has = False
        if not has or not _in_cmap(f, cp):
            continue
        adv = int(round(f.getlength(ch)))
        if ch == " ":
            glyphs[cp] = {"cp": cp, "adv": adv, "w": 0, "h": 0, "xo": 0, "yo": 0, "bits": []}
            continue
        x0, y0, x1, y1 = f.getbbox(ch)
        m = f.getmask(ch, mode="1")
        w, h = m.size
        bits = [[1 if m.getpixel((x, y)) else 0 for x in range(w)] for y in range(h)]
        # getbbox y is from the top of the ascent; the mask starts at y0.
        glyphs[cp] = {"cp": cp, "adv": adv, "w": w, "h": h, "xo": x0, "yo": ascent - (y0 + h), "bits": bits}
    return ascent, descent, glyphs


_cmaps = {}


def _in_cmap(f, cp):
    from fontTools.ttLib import TTFont

    path = f.path
    if path not in _cmaps:
        _cmaps[path] = set(TTFont(path).getBestCmap())
    return cp in _cmaps[path]


# Accent marks for HaxrCorp, drawn above the x-height (lower case) or the cap
# height (upper case). '#' = ink.
MARKS = {
    "acute": [".#", "#."],
    "grave": ["#.", ".#"],
    "circ": [".#.", "#.#"],
    "diaer": ["#.#"],
}
COMPOSE = {
    "à": ("a", "grave"), "â": ("a", "circ"), "ä": ("a", "diaer"),
    "é": ("e", "acute"), "è": ("e", "grave"), "ê": ("e", "circ"), "ë": ("e", "diaer"),
    "î": ("ı", "circ"), "ï": ("ı", "diaer"),
    "ô": ("o", "circ"), "ö": ("o", "diaer"),
    "ù": ("u", "grave"), "û": ("u", "circ"), "ü": ("u", "diaer"),
    "À": ("A", "grave"), "Â": ("A", "circ"), "É": ("E", "acute"), "È": ("E", "grave"),
    "Ê": ("E", "circ"), "Î": ("I", "circ"), "Ô": ("O", "circ"), "Ù": ("U", "grave"), "Û": ("U", "circ"),
}


def to_canvas(g):
    """Glyph -> dict of ink pixels {(x, y_above_baseline)}."""
    px = set()
    for r, row in enumerate(g["bits"]):
        for c, b in enumerate(row):
            if b:
                px.add((g["xo"] + c, g["yo"] + g["h"] - 1 - r))
    return px


def from_canvas(cp, adv, px):
    xs = [p[0] for p in px]
    ys = [p[1] for p in px]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    w, h = x1 - x0 + 1, y1 - y0 + 1
    bits = [[1 if (x0 + c, y1 - r) in px else 0 for c in range(w)] for r in range(h)]
    return {"cp": cp, "adv": adv, "w": w, "h": h, "xo": x0, "yo": y0, "bits": bits}


def compose_haxr(glyphs):
    cap = max(y for (_, y) in to_canvas(glyphs[ord("H")])) + 1  # 7
    xh = max(y for (_, y) in to_canvas(glyphs[ord("x")])) + 1  # 5
    for ch, (base, mark) in COMPOSE.items():
        if base == "ı":  # dotless i: the i without its dot
            g = glyphs[ord("i")]
            px = {p for p in to_canvas(g) if p[1] < xh}
        else:
            g = glyphs[ord(base)]
            px = to_canvas(g)
        top = cap if ch.isupper() else xh
        gap = 0 if ch.isupper() else 1
        m = MARKS[mark]
        mw = len(m[0])
        gx = [p[0] for p in px]
        cx = (min(gx) + max(gx) + 1) // 2  # centre of the letter
        left = cx - mw // 2
        for r, row in enumerate(m):
            y = top + gap + (len(m) - 1 - r)
            for c, v in enumerate(row):
                if v == "#":
                    px.add((left + c, y))
        adv = max(g["adv"], max(p[0] for p in px) + 2)
        glyphs[ord(ch)] = from_canvas(ord(ch), adv, px)
    # ç: c with a cedilla below the baseline.
    px = to_canvas(glyphs[ord("c")])
    gx = [p[0] for p in px]
    cx = (min(gx) + max(gx) + 1) // 2
    px |= {(cx, -1), (cx - 1, -2), (cx, -2)}
    glyphs[ord("ç")] = from_canvas(ord("ç"), glyphs[ord("c")]["adv"], px)
    pxC = to_canvas(glyphs[ord("C")])
    gx = [p[0] for p in pxC]
    cx = (min(gx) + max(gx) + 1) // 2
    pxC |= {(cx, -1), (cx - 1, -2), (cx, -2)}
    glyphs[ord("Ç")] = from_canvas(ord("Ç"), glyphs[ord("C")]["adv"], pxC)
    # Plus-minus: the plus raised by one row, a bar on the baseline.
    pxp = {(x, y + 1) for (x, y) in to_canvas(glyphs[ord("+")])}
    xs = [x for (x, _) in pxp]
    pxp |= {(x, 0) for x in range(min(xs), max(xs) + 1)}
    glyphs[ord("±")] = from_canvas(ord("±"), glyphs[ord("+")]["adv"], pxp)
    # Degree sign.
    glyphs[ord("°")] = from_canvas(ord("°"), 4, {(1, cap), (0, cap - 1), (2, cap - 1), (1, cap - 2)})
    return cap


def cap_height(glyphs):
    return max(y for (_, y) in to_canvas(glyphs[ord("H")])) + 1


def emit(name, ascent, descent, cap, glyphs, out):
    cps = [ord(c) for c in CHARSET if ord(c) in glyphs]
    missing = [c for c in CHARSET if ord(c) not in glyphs]
    if missing:
        print(f"// {name}: missing {''.join(missing)!r}", file=out)
    data, table = [], []
    for cp in cps:
        g = glyphs[cp]
        off = len(data)
        nb = (g["w"] + 7) // 8
        for row in g["bits"]:
            for b in range(nb):
                v = 0
                for i in range(8):
                    x = b * 8 + i
                    if x < g["w"] and row[x]:
                        v |= 0x80 >> i
                data.append(v)
        table.append((cp, g["adv"], g["w"], g["h"], g["xo"], g["yo"], off))
    print(f"static const uint8_t {name}_bits[{len(data)}] = {{", file=out)
    for i in range(0, len(data), 16):
        print("    " + ",".join(f"0x{v:02x}" for v in data[i:i + 16]) + ",", file=out)
    print("};", file=out)
    print(f"static const font_glyph_t {name}_glyphs[{len(table)}] = {{", file=out)
    for cp, adv, w, h, xo, yo, off in table:
        c = chr(cp)
        cc = "\\\\" if c == "\\" else ("\\'" if c == "'" else c)
        print(f"    {{0x{cp:04x}, {adv}, {w}, {h}, {xo}, {yo}, {off}}}, // '{cc}'", file=out)
    print("};", file=out)
    print(
        f"const font_t {name} = {{{ascent}, {descent}, {cap}, {len(table)}, {name}_glyphs, {name}_bits}};\n",
        file=out,
    )


def main():
    out = sys.stdout
    a1, d1, helv = parse_bdf(os.path.join(HERE, "fonts", "helvB08.bdf"))
    helv = {cp: g for cp, g in helv.items() if 0 <= cp < 0x110000 and chr(cp) in CHARSET}
    a2, d2, haxr = ttf_glyphs(os.path.join(HERE, "fonts", "haxrcorp4089.ttf"), 16)
    cap2 = compose_haxr(haxr)
    print("// Generated by tools/genfont_flipper.py. Do not edit.", file=out)
    print("// font_primary: helvB08, (c) Adobe Systems / DEC, X11 licence.", file=out)
    print("// font_secondary: HaxrCorp 4089 by sahwar, CC BY-SA 3.0; accented", file=out)
    print("// letters composed by the generator (same licence).", file=out)
    print("// See tools/fonts/LICENSE-fonts.md.", file=out)
    print('#include "font.h"\n', file=out)
    emit("font_primary", a1, d1, cap_height(helv), helv, out)
    emit("font_secondary", a2, d2, cap2, haxr, out)


if __name__ == "__main__":
    main()
