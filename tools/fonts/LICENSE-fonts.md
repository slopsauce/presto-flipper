# Polices de l'interface

Les deux polices de texte de l'interface du Flipper Zero, converties en
tableaux C par `tools/genfont_flipper.py` (`src/font_flipper.c`). Le code du
firmware n'est pas concerné par ces licences, seulement les données de police.

## helvB08.bdf (Flipper FontPrimary)

Adobe Helvetica Bold 11 px, BDF X11 (copie de u8g2, `tools/font/bdf`).
Notice d'origine, à conserver avec toute copie :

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

HaxrCorp 4089, Copyright sahwar 2009, sous licence Creative Commons
Attribution - Partage dans les mêmes conditions 3.0 (CC BY-SA 3.0),
https://creativecommons.org/licenses/by-sa/3.0/ (copie de u8g2,
`tools/font/ttf`).

La police n'a pas de lettres accentuées : `genfont_flipper.py` compose
à â ä ç é è ê ë î ï ô ö ù û ü À Â Ç É È Ê Î Ô Ù Û et ° à partir des lettres de
base et de petits signes. Ces glyphes composés, et la police convertie dans
`src/font_flipper.c`, sont une adaptation de HaxrCorp 4089, diffusée sous la
même licence CC BY-SA 3.0.
