# Player

![The Player window](img/player.png)

## What it does

A small music player for WAV, MP3, XM and MOD files. Open it from the Start menu:
**Accessories**, **Music Player**, or run `player [file]`. The File Manager
opens a `.wav`, `.mp3`, `.xm` or `.mod` file in it too. Its window is dark whatever the theme.

## How to use it

### What it shows

- The **state** (play, pause or stop icon) and the **time** in 7-segment
  digits: the time played. A click on the digits switches to the time left
  (a lit `-` shows it).
- The file name, which scrolls when it is longer than the box, and the
  format: rate, bits and mono or stereo (for an MP3, rate, bitrate and mono or stereo, as `44.1kHz 128kbps stereo`; for a MOD, `44.1kHz MOD 4ch`; for an XM, `44.1kHz XM 8ch`). When something is wrong the red
  message `NOT AUDIO`, `UNSUPPORTED`, `AUDIO BUSY` or `NO AUDIO` takes the
  format's place until the next file plays.
- The **spectrum**: 16 bars, low pitches on the left, that move with the
  music you are hearing. Each bar is up to six cells tall (10 dB per cell); a
  red cap holds the highest level for half a second and then falls. When you
  pause or stop, the bars fall to zero.
- The **seek bar**: click or drag it, and the song jumps when you let go.
- The **volume** wedge: click or drag it to set the computer's master volume
  in steps of 5. It is the same volume as the one in the Settings app and the
  `volume` command; the Player reads it again when the window gets the focus.

### Limits

- Pause, stop and seek act at once on what the player sends, but the sound
  already queued in the computer (about 0.2 s) still plays.
- Only two sounds can play at once (all programs): when both are taken the
  message is `AUDIO BUSY`.
- Files: see [play](../shell/play.md) (WAV with 8, 16, 24 or 32-bit
  integer or float samples, or MP3, one or two channels, 8000 to 48000 Hz).

## Keys

The buttons are, left to right: previous, play, pause, stop, next and open.

| Key | Action |
|---|---|
| space | play, or pause and resume |
| left, right | seek 5 seconds back or forward |
| up, down | volume +5, -5 |
| `n`, `p` | next, previous file |
| `s` | stop |
| Ctrl+O | open a file |

**Previous** restarts the song when more than 3 seconds have played, else it
goes to the previous file. When a song ends the next file of the same folder
plays (the folder's `.wav`, `.mp3`, `.xm` and `.mod` files in alphabetical order, ignoring case); after
the last one the player stops. A file that cannot be played is skipped when
the player moves on by itself, but not when you ask for it, so you can see why.
