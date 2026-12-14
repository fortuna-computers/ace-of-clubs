# Plan: `player`, the GUI music player (11.10c1, 11.10c2)

Two DEVELOP sessions, one commit each. Both need 11.10a (`sdk/wav/wav.h`,
plan [`wav-lib.md`](wav-lib.md)) and 11.3c2 (`ace_pcm_open`, plan [`audio-pcm.md`](audio-pcm.md)); the
volume bar needs 11.3d (`ace_audio_volume`, plan [`audio-volume.md`](audio-volume.md)). Check
`wav_open` and `ace_pcm_open` exist first; if either is missing, stop. If
`ace_audio_volume` is missing, build without the volume bar (leave its
space empty) and note it in the commit. 11.10b (`play`) is not needed but
its pure core helps: if `programs/sh/play/play_core.c` exists, reuse
`play_fmt_time` by compiling that file in (don't copy it).

## Goal

A compact, sleek WM music player in the spirit of Winamp (our own design:
no copied skin, layout or artwork): a black LCD with green 7-segment time,
a scrolling title, a spectrum, a seek bar, transport buttons and a volume
bar, all drawn in code.

## Decisions

- `.claude/modules/apps/player.md`: "WAV playback (11.10)" (look, playlist,
  pause and position).
- What the code needs beyond the entry:
  - **Window:** `player [file.wav]`, title "Player", client area 280×116,
    not resizable. One custom widget (`ui_widget_new`, see the example at
    the top of `sdk/ui/ui.h`) fills it and holds the focus; it draws with
    `ui_draw_rect/line/text` and fixed palette indices, not `ui_color`
    (always dark, ignores `UI_MSG_THEME`).
  - **Palette** (the card's 16 colors, `fortuna.pal`; there is no gray):
    body and LCD background 0 (black); unlit 7-segment segments and
    tracks 2 (dark green, 0/61/0); lit segments, text, icons 6 (bright
    green); button outlines and seek fill 4 (green); button pressed fill
    2 with icon 6; spectrum bars 4 with the top cell 14 (yellow); peak
    caps 8 (red); "AUDIO BUSY"/errors 8.
  - **Layout** (x, y, w, h in the client area; DEVELOP may nudge by a few
    pixels to fit the font, keep the proportions):
    - LCD panel (4, 4, 272, 56), outline 2.
      - State icon (8, 8): ▶ triangle / ⏸ two bars / ⏹ square, 7×7.
      - Time (20, 8, ~90×28): 4 digits `M:SS` (or `MM:SS`) of 7-segment
        digits 14×26 each, segment thickness 3, unlit segments drawn in
        2 so the digit outline shows (LCD look); a leading `-` segment in
        remaining mode. A click on the time toggles elapsed/remaining.
      - Title (116, 8, 156×12): file name without `.wav`; when longer
        than the box, scrolls left one character every 250 ms with
        `   ***   ` between repeats (pure helper, below).
      - Format line (116, 22): `44kHz 16bit stereo` (`src_bits`, `float`
        for float, `mono`/`stereo`).
      - Spectrum (116, 34, 156×24): 16 bars, 8 px wide, 2 px gap, in
        6 cells of 3 px + 1 px gap (11.10c2; in c1 the area stays black).
      - Message line: "AUDIO BUSY", "NO AUDIO", "NOT A WAV", "UNSUPPORTED"
        replace the format line in 8 until the next file plays.
    - Seek bar (4, 66, 272, 6): track 2, filled part 4, a 3 px bright
      thumb 6. Click or drag (pointer grab while held) seeks on release;
      the thumb follows during the drag.
    - Buttons (4, 80): six 26×20 buttons with 2 px gaps: ⏮ ▶ ⏸ ⏹ ⏭ ⏏,
      outline 4, icon 6, filled 2 while pressed (mouse down → up inside
      fires, like a ui button). Icons drawn with lines/rects/filled
      triangles (`ui_draw_line` per row).
    - Volume bar (184, 84, 92, 12): a ramp of 10 cells growing in height
      left to right (classic volume wedge), lit cells 6 up to the volume,
      unlit 2; click/drag sets it (`ace_audio_set_volume`, rounded to 5);
      `VOL 50` text under it is optional if it fits.
  - **Pure core** `programs/wm/player/player_core.[ch]` (no ui, no ace
    calls, host-tested):
    ```c
    // The 7 segments (bit 0 a ... bit 6 g) lit for c ('0'-'9', '-', ' ').
    uint8_t pl_segments(char c);
    // The visible slice of a scrolling title: box_chars wide, at step.
    void pl_title_window(const char *title, int box_chars, unsigned step,
                         char *out, size_t n);
    // Folder playlist: sorted .wav names (case-insensitive ext and order)
    // of dir_names[0..n); index of cur in it, or -1.
    int pl_playlist(const char **names, int n, const char *cur,
                    const char **out, int max);
    // Prev rule: restart when more than 3 s played, else the previous.
    bool pl_prev_restarts(uint32_t pos_frames, uint32_t rate);
    // Seek bar: x in [0, w) to a frame; frame to a fill width.
    uint32_t pl_x_to_frame(int x, int w, uint32_t frames);
    int pl_frame_to_x(uint32_t frame, int w, uint32_t frames);
    ```
    The folder is read with `opendir`/`readdir` in `player.c`; the core
    only filters and sorts.
  - **Playback** (in `player.c`): state STOPPED/PLAYING/PAUSED. Play opens
    `ace_pcm_open(rate, 16, channels)`, sets `O_NONBLOCK` and adds
    `ui_watch_fd(fd, POLLOUT, ...)`; the callback reads up to 1024
    frames (keeping an unwritten rest) and writes until `EAGAIN`. Pause
    removes the watch (the ring plays out); resume adds it. Stop / end of
    file: `ui_unwatch_fd`, `close` (the tail drains), `wav_seek(0)`. At
    the end of a file, Next (and stop after the last). A 250 ms repeating
    `ui_timer` redraws the LCD time, scrolls the title, moves the seek
    bar. Position = frames fed − `8192 * rate / 44100` (the ring's depth
    in input frames), floored at 0; at end of file the time shows the
    full length.
  - **Keys** (USB HID on `UI_MSG_KEY_DOWN`): Space play/pause, Left/Right
    ±5 s, Up/Down volume ±5, `n`/`p` next/prev, `s` stop, Ctrl+O open
    (the ⏏ button too: `ui_file_dialog_run(win, UI_FILE_OPEN, "Open",
    "WAV audio|*.wav;*.WAV|All files|*", path, sizeof path)`, starting in
    the current file's folder). ▶ while
    paused resumes, while playing restarts nothing (no-op).
  - Volume: read with `ace_audio_volume()` at start and on window focus
    (`UI_MSG_FOCUS` or the window's focus event; the WM's bar may change
    it), no polling.
  - Errors: as the message line above; a file that fails is not skipped
    automatically (the user sees why), except during auto-advance, where
    it moves on to the next.

## 11.10c1: the window (M)

1. `programs/wm/player/player.c` (window, drawing, input, playback) and
   `player_core.[ch]`; built like `calc` (`kernel/main/rom.cmake:68`,
   `program_sources_player ${ACE_UI} ${ACE_WAV}`; follow how `calc` is
   listed). If `player.c` grows past ~600 lines, split the drawing into
   `player_draw.c`.
2. Start menu: `Music Player = /sys/wm/player` under `[Accessories]` in
   `programs/etc/start.menu` (use the path the file's other entries use;
   1.7 may have changed it). Files app: `.wav` → `player` in
   `programs/wm/files/files_open.c` (a new `FO_PLAYER`, `has_ext(name,
   "wav")` before the binary check; its path in `fo_opener_path`), and a
   case in `programs/wm/files/test/test_files.c`.
3. Host tests `programs/wm/player/test/test_player.c` in `test/host.mk`:
   segments for every digit and `-`; title window (short title unchanged,
   long one at steps 0, 1 and wrapping through the separator); playlist
   (mixed case `.WAV`, non-WAV names dropped, order, cur found / not
   found, `max` respected); prev rule at 2.9 s and 3.1 s; seek mapping at
   0, middle, w−1, frames 0.
4. Docs: `doc/user/apps/gui/player.md` (model: `calc.md`: what it shows,
   buttons, keys, playlist, the pause lag), linked from
   `doc/user/apps/gui/README.md` and `doc/README.md`'s tree; a screenshot
   (`kernel/tools/screenshot.py -w doc/user/apps/gui/img/player.png`,
   keep the `.fvb` too, as for `term`) while a song plays.
   `.claude/modules/apps/player.md` Code map: the `player` files.
   `.claude/COVERAGE.md`: host tests; "Checks by hand": the look, the
   seek bar drag, the volume bar against the WM's bar (11.8b), Files
   opens a `.wav`.
5. `make test`, build the firmware, run the full battery once (no board
   test of its own: the battery runs without the WM). Commit ("GUI:
   11.10c1 player, the music player window"), mark 11.10c1 done in
   `TASKS.md`. Keep this plan (c2 left). Push.

## 11.10c2: the spectrum (S)

1. `programs/wm/player/player_fft.[ch]` (pure C, host-tested):
   ```c
   #define PL_FFT_N 256
   // In place, radix-2, Q15 fixed point, scaled by 1/2 per stage.
   void pl_fft(int16_t *re, int16_t *im);
   // 16 bar levels 0..6 from PL_FFT_N mono samples: Hann window, FFT,
   // magnitude of bins 1..127 grouped in 16 log-spaced bands (edges in a
   // table), each band's max in dB mapped to 0..6 cells (floor -60 dB).
   void pl_bars(const int16_t *mono, uint8_t bars[16]);
   ```
   Twiddle and Hann tables as `static const int16_t` arrays (generated by
   a comment-documented formula; no float at run time).
2. Samples: `player.c` keeps the last ~0.5 s of fed mono frames
   ((L+R)/2) in a ring; each 66 ms timer tick (a second `ui_timer`, only
   while PLAYING) takes the 256 frames that end at "fed − ring depth"
   (what is audible now), calls `pl_bars`, and redraws only the spectrum
   area. Peak caps: hold the max for 500 ms then fall one cell per 66 ms;
   bars rise at once and fall one cell per tick. Paused or stopped: bars
   fall to 0, then the timer stops.
3. Host tests in `test_player.c` (or `test_player_fft.c`): a full-scale
   sine at the center frequency of bands 0, 7 and 15 (at 44100 Hz) lights
   that band highest; silence → all 0; DC → band 0 at most 1 (bin 0 is
   excluded); the FFT of an impulse is flat.
4. Measure: log once how long `pl_bars` takes on the board (`esp_timer`
   not available to programs: use `clock_gettime` over 100 calls) and put
   the number in the commit message; it should be well under 1 ms.
5. Docs: the spectrum in `doc/user/apps/gui/player.md`; Code map entry;
   refresh the screenshot. Commit ("GUI: 11.10c2 player spectrum"),
   delete this plan, mark 11.10c2 done and move 11.10 to Part 2 of
   `TASKS.md` (if 11.10a and b are done). Push.

## Open

- The spectrum is computed on what the program fed, shifted by the ring's
  nominal depth; if it looks out of step with the sound, a kernel call for
  the queued frames would fix it (not planned).
