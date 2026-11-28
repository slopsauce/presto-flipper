# UI fonts

The two text fonts of the Flipper Zero UI, converted to C arrays by
`tools/genfont_flipper.py` (`src/font_flipper.c`). These licences cover the
font data only, not the firmware code.

## helvB08.bdf (Flipper FontPrimary)

Adobe Helvetica Bold 11 px, X11 BDF (copied from u8g2, `tools/font/bdf`).
Original notice, to be kept with any copy:

```
 Copyright 1984-1989, 1994 Adobe Systems Incorporated.
 Copyright 1988, 1994 Digital Equipment Corporation.

 Adobe is a trademark of Adobe Systems Incorporated which may be
 registered in certain jurisdictions.
 Permission to use these trademarks is hereby granted only in
 association with the images described in this file.

 Permission to use, copy, modify, distribute and sell this software
 and its documentation for any purpose and without fee is hereby
 granted, provided that the above copyright notices appear in all
 copies and that both those copyright notices and this permission
 notice appear in supporting documentation, and that the names of
 Adobe Systems and Digital Equipment Corporation not be used in
 advertising or publicity pertaining to distribution of the software
 without specific, written prior permission.  Adobe Systems and
 Digital Equipment Corporation make no representations about the
 suitability of this software for any purpose.  It is provided "as
 is" without express or implied warranty.
```

## haxrcorp4089.ttf (Flipper FontSecondary)

HaxrCorp 4089, Copyright sahwar 2009, under the Creative Commons
Attribution-ShareAlike 3.0 licence (CC BY-SA 3.0),
https://creativecommons.org/licenses/by-sa/3.0/ (copied from u8g2,
`tools/font/ttf`).

The font has no accented letters: `genfont_flipper.py` composes
à â ä ç é è ê ë î ï ô ö ù û ü À Â Ç É È Ê Î Ô Ù Û, ° and ± from the base letters
and small marks. These composed glyphs, and the converted font in
`src/font_flipper.c`, are an adaptation of HaxrCorp 4089, released under the
same CC BY-SA 3.0 licence.
