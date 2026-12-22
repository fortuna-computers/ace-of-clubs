# File formats

The files the system reads and writes, other than text you edit by hand. The
settings (`system.conf`), the themes and the Start menu are in
[Configuration](../user/configuration.md).

## The palette

The graphics card shows 16 colors, and every color in the system (windows,
drawing calls, images, the games, the themes) is an **index 0 to 15**. The
index is the pin pattern of the card's resistor DAC: bit 3 is red, bits 2 and 1
are green, bit 0 is blue. Index 0 is black and 15 is white. There is no gray:
shades of it come from patterns of dots (a dithered fill).

To draw with these colors on the PC, load `sdk/ace.pal` into your paint program
(GrafX2, Aseprite, GIMP and Paint Shop Pro read it). It holds the 16 colors in
index order, in the JASC-PAL text format, with the RGB values the card shows
(the card's `fb_palette`; yellow and white are tuned to the monitor). Paint
programs like GrafX2 always have 256 palette slots, so the file fills slots 16
to 255 with black: use only the first 16 (indices 0-15). A pixel drawn with a
higher slot keeps that index when saved and is not a color of the card.

## FVB images

An FVB ("Fortuna VGA Bitmap") file is a picture in the 16-color palette, 4 bits
per pixel. The [Pixel Editor](../user/apps/gui/pixed.md) reads and writes it
(also as `.fvb.gz`, gzip-compressed), the `ui` image widgets and
`game.graphics.newImage` load it, and [`screenshot`](../user/apps/gui/screenshot.md)
saves one. On a PC, `fvb-convert` (in the graphics card's repository) converts
between FVB and PNG, JPG or BMP. On the board, [`<image.h>`](image.md) makes an
FVB from a PNG, JPEG, GIF or BMP in memory.

All numbers are little endian. The header is 9 bytes:

| Field | Size | Description |
|---|---|---|
| Magic | 2 | the letters `FB` |
| Version | 1 | the format version |
| Width | 2 | in pixels |
| Height | 2 | in pixels |
| Transparent color | 1 | 0-15: pixels of this color are not drawn; 255: none |
| Format | 1 | 0 = uncompressed, 1 = RLE |

The pixels follow, row by row:

- **Format 0:** two pixels per byte, the first in the upper 4 bits. With an odd
  width each row ends with a half byte of zeros.
- **Format 1 (RLE):** each byte is a run: the upper 4 bits are the count minus
  one (1 to 16 pixels), the lower 4 bits the color. A run never crosses into
  the next row.

The card stores every image uncompressed once it is uploaded, so RLE only saves
space on the SD card and on the way to the card.

## FVF fonts

An FVF file is a fixed-width bitmap font, one bit per pixel, stored as a
character sheet. The five built-in fonts (0 to 4) need no file; a program may
upload its own to a font slot (`wm_font_alloc` in
[wm_client.h](gui/wm-client.md)). All numbers are little endian.

| Field | Size | Description |
|---|---|---|
| Magic | 2 | the letters `FF` |
| Version | 1 | the format version |
| Format | 1 | 0 = uncompressed |
| Character width | 1 | in pixels |
| Character height | 1 | in pixels |
| Characters per sheet row | 2 | the sheet's columns |
| Range count | 1 | the number of Unicode ranges |
| Replacement character | 4 | the code point drawn for a character the font lacks |

Then one entry per range: the first code point (4 bytes) and the number of
characters (2 bytes). The characters follow in the sheet in that order, range by
range. The sheet is (characters per row x width) pixels wide and (rows x
height) tall; one bit per pixel, 1 is ink, the leftmost pixel in bit 7, and each
pixel row starts on a new byte.

The system ships three FVF fonts in `/sys/fonts` (`fixed-6x10`, `terminus-6x12`, `terminus-10x20`, with
Terminus's license; how they were made: `programs/fonts/README`). The two Terminus fonts have 930
characters (Latin, Greek, Cyrillic, punctuation such as curly quotes and dashes, box drawing);
`fixed-6x10` has only ASCII and Latin-1 (U+00A0 to U+00FF). Any other character draws as `?`. Fonts of your own go to `/sd/fonts`; programs name a font by its path ([ui_font.h](gui/ui-font.md)). `fontsmoke` (in `/sd/tests` after a
board run) uploads font files to slots and draws a line of text in each.

## UI art sheet

Every built-in image of the system (the menu bar's icons, the About card, the title-bar boxes,
the file and message-box icons, the check mark and radio dot, the Gopher, player and weather
icons) is drawn in one picture, `art/ui/sheet.png`, so the look can be redrawn in a paint
program. `make art` (in `kernel/`; needs Python 3 with Pillow, which nothing else needs) turns it
into C files that are committed next to their users: `sdk/ui/ui_art_data.c`,
`programs/wm/wm/wm_art_data.c`, `programs/wm/gopherwin/gopher_art_data.c`,
`programs/wm/player/player_art_data.c` and `programs/wm/weather/weather_art_data.c` (each with a
`.h`). Ordinary builds never read the sheet.

The sheet is an 8-bit indexed PNG, 256 pixels wide, with the palette `art/ui/sheet.pal`
(JASC-PAL, like [`sdk/ace.pal`](#the-palette)). A pixel inside an image is:

| Index | Meaning |
|---|---|
| 0-15 | the card's color of that index |
| 16 | transparent (pink in the sheet) |
| 17 | ink: drawn in the color the program passes (the theme's, for a glyph that follows the theme) |

Any other index inside an image is an error. An image that has transparent pixels may use at
most 14 different colors from 0-15 if it also has ink, 15 if not. Pixels outside every image
(the gutters) are ignored.

`art/ui/sheet.txt` says where each image is: one line `name group x y w h` (`#` starts a
comment). `group` is `ui`, `wm`, `gopher`, `player` or `weather` and picks the output file; a
name is a C identifier, unique (the C object is `ART_` and the name in capitals). The images'
sizes are fixed by the code that draws them: to change one, change the code too.

`make art` also writes `art/ui/guide.png`: the sheet at 4x with each image outlined and named,
to find your way. To redraw: edit `sheet.png` keeping the palette (indexed color, 256 entries),
run `make art`; an error names the image and the pixel (`art: close_box (3,7): index 23 is not
0-17`) and nothing is written.

## Games and projects

- A **game** is a Lua script, or a folder with a `main.lua` (and its images and
  sounds beside it): see [`game`](../user/apps/gui/game.md) and
  [Games in Lua](../game/game-lua.md). Games in C are programs.
- An **IDE project** is a folder; the IDE keeps no project file. Its Git menu
  works when the folder holds a `.git` folder ([git](../user/apps/shell/git.md)).
- An **XM** (`.xm`), **MOD** (`.mod`), **WAV** and **MP3** are read by the [audio file
  reader](audiofile.md).
- A **theme** is a `.conf` file of the same shape as `system.conf` (see
  [Configuration](../user/configuration.md#themes)).
