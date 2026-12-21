# Pixel Editor

## What it does

Draws small pictures in the graphics card's image format, FVB: 16 fixed colors
(4 bits a pixel), at most one of them transparent. A picture made here shows
on the card unchanged. Open it from the Start menu: **Programming**, **Pixel
Editor**, or open a `.fvb` file in the [File Manager](files.md), which shows it in the
[Image Viewer](imgview.md) first: its **File**, **Edit in Pixel Editor** leads here.

```
pixed [file]
```

With a file name that does not exist yet, the editor starts a new image that
will be saved under that name. Exit codes: 0, 1 (the window manager can't be
reached), 2 (more than one argument).

## How to use it

### The window

- **Left**: the tool buttons, the palette with the pair of current colors, and
  a 1:1 preview of the image (the part in the middle when it is larger than
  the box).
- **Right**: the picture, enlarged. Scroll bars appear when it doesn't fit; the
  mouse wheel scrolls up and down, with Shift sideways.
- **Bottom**: the status bar, `12, 7 | color 9 | 32x32 | 8x`: the pixel under
  the pointer (blank outside the picture), its color, the size and the zoom.

### Tools and colors

The left mouse button paints with the **primary** color, the right button with
the **secondary** one. Pick the tool in the left panel or in the **Tools** menu.

| Tool | What it does |
|---|---|
| Pencil | Draws as you drag, with no gaps. |
| Line | A line from the press to the release; it follows the pointer until you let go. |
| Rect | The outline of a rectangle between the two corners. |
| Filled | A filled rectangle. |
| Fill | Fills the connected area (4 directions) of the clicked color. |
| Pick | Takes the color under the pointer as the primary (left button) or secondary (right button) color. |

The palette is the card's 16 colors, which can't be changed. A left click on a
swatch makes it the primary color, a right click the secondary color. The two
squares beside the swatches show the pair.

### Transparency

At most one color is transparent. **Image > Transparent: Primary Color** makes
the primary color transparent (it is marked **T** in the palette and drawn as a
checkerboard); **Image > No Transparency** goes back. There is no eraser: paint
with the transparent color.

### Zoom and grid

**View > Zoom In** and **Zoom Out** (Ctrl+= and Ctrl+-) step through 1, 2, 4, 8,
16 and 32 times, keeping the center of the view. A new or opened picture starts
at the largest zoom (up to 16) that fits the window. **View > Grid** draws a
line between pixels at 4 times and above. **View > Status Bar** shows or hides
the bottom line.

### Undo

Each stroke, fill, flip, clear, canvas size change and transparency change is
one step. Up to 100 steps are kept, within about 1 MB of saved pixels; a new
edit discards the steps that were undone.

### Files

Open and Save use the file dialog, with the filter `FVB images` (`.fvb` and
`.fvb.gz`). Save As adds `.fvb` when the typed name has no extension. The name
decides the compression: a name ending in `.gz` (`cat.fvb.gz`) is saved gzipped,
as `gzip` writes it, and any other name plain. Open reads both, whatever the
name. `gunzip -k cat.fvb.gz` gives the plain file on the same disk. Save writes
version 1 of the format, raw or run-length coded, whichever is smaller. A file
that can't be read or written gives a message naming the file and the reason;
the picture on screen stays as it was. Closing, New and Open ask first when there are unsaved
changes (the title starts with `*`).

On a PC, `fvb-convert` (in the graphics card's repository) converts between
FVB and PNG.

## Keys

| Menu | Items |
|---|---|
| File | New... (Ctrl+N), Open... (Ctrl+O), Save (Ctrl+S), Save As... (Ctrl+Shift+S), Exit |
| Edit | Undo (Ctrl+Z), Redo (Ctrl+Y) |
| View | Zoom In, Zoom Out, Grid, Status Bar |
| Tools | the six tools |
| Image | Canvas Size..., Flip Horizontal, Flip Vertical, Clear, the two transparency items |
| Help | About |

**New** asks for the size as `WxH` (for example `32x32`, from 1x1 up to
640x480) and fills the picture with the secondary color. **Canvas Size**
crops or extends from the top-left corner; the new area takes the secondary
color. **Clear** fills the picture with the secondary color.
