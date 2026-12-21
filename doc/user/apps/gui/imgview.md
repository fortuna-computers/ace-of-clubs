# Image Viewer

## What it does

Shows one picture in a window, fitted to the window and in the graphics card's 16
colors. It opens PNG, JPEG, GIF (the first frame), BMP and FVB files, and gzipped
FVB files (`.fvb.gz`). The [File Manager](files.md) opens every one of these in it.
Start it from the Start menu (**Programming**, **Image Viewer**) or by hand.

```
imgview [file]
```

With no file the window says `Open an image (Ctrl+O)`. A file that can't be read gives
an error box naming the file and the reason, then the Open dialog; Cancel there quits
with status 1. More than one argument prints a usage line and exits 2. Without the
window manager it prints `imgview: can't reach the window manager: ...` and exits 1.

The title is `name - Image Viewer`. The bottom line of the window reads, for example,
`photo.jpg  1024x768 -> 600x450  (Floyd-Steinberg)`: the picture's size, the size shown
and the dithering.

## How to use it

### What you see

The picture is shrunk to fit the area above the status line, keeping its proportions,
and centered. A picture smaller than the area shows at its own size: it is never
enlarged. There is no zoom or panning. Resizing the window converts the picture again
after a short pause (a third of a second), so dragging a corner stays smooth.

The card shows 16 fixed colors, so the picture is reduced to them. Transparent pixels
take the window's background color.

### Limits

- A JPEG or PNG over 50 megapixels, or a GIF or BMP (or an interlaced PNG) over 1 megapixel, is refused: `too large (over 50 megapixels for JPEG and PNG, 1 for the other formats)`.
- A JPEG or PNG is decoded straight to about the size of the screen (848 x 480 or 640 x 480), so a photo of several megapixels opens: the viewer never keeps the full-size picture. The status line shows the file's own size, then the size on the card. A progressive JPEG over 0.4 megapixels shows as a small preview (one eighth of its size) and the status line ends with `, preview`: save it as a baseline JPEG to see it whole.
- A file that is not a picture, or is damaged: `not an image this viewer reads`.
- The decoded picture (3 bytes a pixel, at most about the screen's size for JPEG and
  PNG, the file's own size for the other formats) is kept until the next one opens.
- If the card has no room for the converted picture, the viewer tries once at half the
  size in each direction. If that fails too, the window says `Not enough graphics
  memory`; closing other windows that hold pictures frees room, and a resize tries again.
- A picture that fails to open leaves the previous one on screen.

## Keys

| Item | Key | Does |
|---|---|---|
| File, Open... | Ctrl+O | pick a picture with the file dialog (filter `Images`) |
| File, Edit in Pixel Editor | Ctrl+E | starts [Pixel Editor](pixed.md) on the file; only for `.fvb` and `.fvb.gz` files. The viewer stays open |
| File, Exit | | closes the window |
| View, Previous | PgUp, Left | the previous picture in the same folder |
| View, Next | PgDn, Right | the next picture in the same folder |
| View, Floyd-Steinberg / Ordered / None | | the dithering, with a check mark on the one in use |
| Help, About | | a short description |

Previous and Next walk the picture files of the folder (the names the viewer opens),
ordered by name without regard to case, and wrap around. The folder is read again on
each step.

The dithering decides how the 16 colors are mixed. Floyd-Steinberg (the default) is best
for photographs. Ordered uses a fixed pattern. None picks the nearest color only: flat
bands, right for logos and drawings. See [the image library](../../../developer/image.md).
