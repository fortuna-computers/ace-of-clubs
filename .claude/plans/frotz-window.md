# Plan: Frotz OS layer on the screen widget (14.28d)

## Goal

`frotz STORY` plays in a window: Frotz's `os_*` functions on the 14.28c widget, menus,
the input line, timed and single-key input, save/restore/transcript through the file
dialog, beeps. After 14.28c.

## Decisions

modules/apps/frotz.md "Frotz (14.28)". Exact choices:
- Files in `programs/wm/frotz/`: `frotz.c` (main, window, menus, config), `zos_screen.c`
  (output `os_*`: display, styles, colors, cursor, erase, scroll, window sizes),
  `zos_input.c` (`os_read_line`, `os_read_key`, timeouts, history), `zos_file.c`
  (`os_read_file_name`, `os_path_open`, story lookup), `zos_misc.c` (sound, fatal,
  random seed, `os_init_screen` header flags). The list of `os_*` to implement is
  upstream's `programs/lib/frotz/common/frotz.h` ("Interface to the OS") and how the
  dumb front end does each (`programs/sh/dfrotz/`) is the reference.
- Build: `program_sources_frotz` gets the core (as `dfrotz` in 14.28b; or `USES` the
  shared library if Andre chose that there), `program_uses_frotz ui` once 16.58c is done.
- Event loop: the core runs on the main thread. `os_read_line`/`os_read_key` loop
  `poll(ui_fd(), timeout = min(ui_next_timeout(), Z timeout))` + `ui_dispatch()` until
  the widget's key handler stored an answer, the Z timeout passed (return
  `ZC_TIME_OUT`) or the window closed. Never call into the core from a ui callback.
- Closing the window (`UI_CLOSE` or File > Quit): message box "Quit? Unsaved progress is
  lost." Yes/No; Yes → `exit(0)` from the read loop (the core has nothing to flush).
- Input line: Left/Right/Home/End/Backspace/Delete, printable keys inserted, Enter ends;
  Up/Down walk the last 20 lines (ring, this process only); the game's terminating
  characters table (function keys, arrows) honored as upstream's dumb does. Keys map to
  `ZC_*` codes (`ZC_ARROW_UP`, `ZC_FKEY_MIN`...).
- Header: `os_init_screen` sets screen rows/cols from `zs_size`, font size 1x1, default
  colors (white on black as Z colors, mapped from the theme), and flags: colors, bold,
  italic, fixed font, timed input yes; pictures and sound samples no; the widget's
  `UI_CHANGED` rewrites the header's size (`h_screen_rows` etc.).
- Colors: Z colors 2-9 and true colors (v5+ `set_true_colour`) map to the nearest card
  palette entry (the 16 base entries; a small table, host-tested).
- Story: `frotz PATH`; a v6 story → error box "Version 6 stories are not supported" and
  exit 1. A missing or unreadable file → error box naming the file and errno text, exit 1.
  No argument: 14.28e's picker; until then, File > Open Story... starts the file dialog.
- Saves: `os_read_file_name` → `ui_file_dialog_run` (Save for save/transcript/record,
  Open for restore/replay), start path `$HOME/zsaves/<story>.qzl` (`.txt` for
  transcripts), folder created on first use (`mkdir`, ENOENT on a missing `$HOME`
  falls back to `/sd`); Cancel returns "no file" to the core (the game prints its
  failure message).
- Menus: File (Open Story..., Restart, Save..., Restore..., Transcript on/off, Quit);
  View (Font...). Save/Restore/Restart type the game's own command into the input line
  (`save`/`restore`/`restart`) only while a line read is pending, else they are greyed.
  Font saved as `[frotz] font` (config API as notepad's `font`).
- Sound: `os_beep(1)` and `os_beep(2)` → `ace_beep()`; `os_start_sample` etc. no-ops.
- Story title for the window: from `zcode.txt` once 14.28e exists, else the file name.

## Steps

1. `zos_screen.c` + `zos_misc.c`: output only; a story that prints and quits (czech.z5)
   runs to its end in the window.
2. `zos_input.c`: line and key input, history, timeouts, the close prompt.
3. `zos_file.c`: file names, saves folder, transcript.
4. `frotz.c`: menus, config, title, error boxes; remove 14.28c's demo `main`.
5. Host tests (below) in `programs/wm/frotz/test/`.
6. `frotz.t`: `frotz /sys/zcode/<story>` opens "Frotz - <title>"; `frotz /nope.z5` exits 1
   with the message on stderr; `frotz` on a v6-version header (a tiny fixture: a copy
   of a story with byte 0 set to 6, written by the test into `/tmp`) exits 1.
7. Docs: `doc/user/apps/gui/frotz.md` (window, keys, menus, saves, transcripts, what is
   not supported: v6, sampled sound), linked from `doc/README.md` and the GUI apps
   index; `doc/user/configuration.md` gets `frotz.font`. Module Code map. COVERAGE
   "Checks by hand": play 10 minutes of a `.z5` (status line, input history, save and
   restore through the dialog, resize mid-game, a timed-input game if one ships).

## Tests

Host: key → `ZC_*` mapping (arrows, function keys, Backspace, Enter, a UTF-8 letter →
ZSCII or the unicode code); color mapping (each Z color, a true color near each base
entry, out-of-range → default); input-line editing (insert in the middle, delete at the
end, Home/End, history Up past the oldest stays, Down past the newest gives an empty
line, 21st entry drops the oldest); saves path (default name from the story file,
`.z5` → `.qzl`). Board: `frotz.t` (step 6).

## Docs

`doc/user/apps/gui/frotz.md`, `doc/README.md`, GUI apps index, `configuration.md`.

## Open

OPEN_QUESTIONS "Frotz (14.28)".
