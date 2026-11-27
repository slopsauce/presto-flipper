# Additional permission (GPL-3.0 section 7)

presto-flipper is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Free
Software Foundation, either version 3 of the License, or (at your option) any
later version. See `LICENSE`.

The firmware is built with libraries whose licences are not compatible with
the GPL (they forbid commercial use): BTstack (BlueKitchen GmbH) and the
cyw43-driver (George Robotics), both shipped with the Raspberry Pi pico-sdk.
So that the built firmware can still be shared, the following permission is
granted:

> Additional permission under GNU GPL version 3 section 7
>
> If you modify this Program, or any covered work, by linking or combining it
> with BTstack (BlueKitchen GmbH) or the cyw43-driver (George Robotics), or a
> modified version of those libraries, containing parts covered by the terms
> of their licences, the licensors of this Program grant you additional
> permission to convey the resulting work. Corresponding Source for a
> non-source form of such a combination shall include the source code for the
> parts of those libraries used as well as that of the covered work.

This permission does not change the terms of BTstack or the cyw43-driver
themselves: a built `.uf2` is only redistributable on their terms
(non-commercial use, or the terms Raspberry Pi provides for its chips).

The font data (`tools/fonts/`, `src/font_flipper.c`) keeps its own licences
(X11 and CC BY-SA 3.0, see `tools/fonts/LICENSE-fonts.md`); the same permission
applies to combining the Program with it.
