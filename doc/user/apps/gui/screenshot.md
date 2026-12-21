# screenshot

## What it does

Takes a picture of the screen, as the graphics card sees it.

`screenshot` asks the window manager for the picture and writes it in the
card's own image format (FVB). It needs the window manager.

## How to use it

```
screenshot [-w] [-d SECONDS] [-o FILE]
```

| Option | Meaning |
|---|---|
| `-w` | the focused window, frame included (default: the whole screen) |
| `-d SECONDS` | wait first, to open a menu meanwhile |
| `-o FILE` | write the `.fvb` file |

Without `-o` the picture goes to standard output as base64 between
`-----BEGIN FVB-----` and `-----END FVB-----` lines. On a PC, the script
`kernel/tools/screenshot.py` collects it over the debug USB port and saves a PNG
and an FVB file.
