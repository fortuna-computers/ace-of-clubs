# Plan: volume button on the bar (11.8b)

One DEVELOP session, one commit. Needs 11.8a (`ace_audio_speaker`,
`ace_audio_set_speaker`; plan [`volume-speaker.md`](volume-speaker.md)), 11.3d
(`ace_audio_volume`, `ace_audio_set_volume`) and 11.3a (`ace_beep`). Check
`sdk/include/ace/audio.h` has all five; if not, stop.

## Goal

A speaker icon on the WM's menu bar, between the Wi-Fi icon and the clock,
opens a drop-down with a master volume slider and a speaker on/off line. The
WM draws and runs it itself, like the calendar under the clock (9.4b). No
protocol change, no card change.

## Decisions

- `.claude/modules/kernel/audio.md`, "Volume button (11.8) planned" (looks,
  keys, polling, no audio). WM background: `.claude/modules/apps/gui.md`,
  "WM menus, Start menu and window states as built (9.1.1-9.1.3)" (the bar is
  one `wm_menu` joined from parts) and "Calendar (9.4b) planned" (a WM popup
  as a drop-down).
- What the code needs beyond the entry:
  ```c
  // wm_volume.h (new, pure C, host-tested)
  typedef struct {
      int w, h;                 // the popup, without the shadow
      int line_y;               // the "Volume N%" text row
      int track_x, track_y, track_w, track_h;   // the slider's track
      int speaker_y;            // the "Speaker" check row (its height: row_h)
      int note_y;               // "Headphones always on"
  } wm_vol_layout_t;
  void wm_vol_layout(int font_w, int font_h, int row_h, wm_vol_layout_t *out);
  // Volume 0-100 for a pointer x (clamped: left of the track 0, right 100).
  int wm_vol_at(const wm_vol_layout_t *l, int x);
  // The knob's centre x for volume v.
  int wm_vol_knob_x(const wm_vol_layout_t *l, int v);
  // What a press at (x, y) hits.
  enum { WM_VOL_NONE, WM_VOL_SLIDER, WM_VOL_SPEAKER };
  int wm_vol_hit(const wm_vol_layout_t *l, int x, int y);
  // Waves to draw on the bar icon: 0 at volume 0, 1 for 1-33, 2 for 34-66,
  // 3 for 67-100.
  int wm_vol_waves(int v);
  ```
  Slider: track 100 px + knob margins at least (so 1 px ≈ 1 step); width of
  the popup is the wider of the slider and the "Headphones always on" text
  plus padding. Steps: keys ±5, clamped 0-100.
- Drag: a press on the slider sets the volume from x and starts a drag;
  motion while dragging sets it again (only when the value changes: each
  `ace_audio_set_volume` is cheap, the save is deferred by the kernel); the
  release ends it and calls `ace_beep()` unless the volume is 0. A release
  outside the popup also ends the drag (no beep needed then: fine either
  way).

## Steps

1. Read first: `programs/wm/wm/wm_calview.c` (whole), `wm_menubar.c` around
   `cal_active` (opening, `bar_mouse`, `bar_key`, draw), `wm_barparts.c`
   (the Wi-Fi icon: `wifi_poll`, `upload_icon`, how a right-side title with
   an icon is built), `wm.h`'s `wm_calview.c` block.
2. `wm_volume.c` / `wm_volume.h`: the pure functions above.
   `programs/wm/wm/test/test_wm_volume.c`, added to `test/host.mk` like
   `test_wm_calendar`:
   - `wm_vol_at`: left edge 0, right edge 100, beyond both clamped, middle
     ≈ 50; `wm_vol_knob_x(wm_vol_at(x))` within 1 px of x on the track;
   - `wm_vol_hit`: on the track (and its knob margin) SLIDER, on the
     Speaker row SPEAKER, on the title and note rows NONE, outside NONE;
   - `wm_vol_waves`: 0→0, 1→1, 33→1, 34→2, 66→2, 67→3, 100→3;
   - layout: every row inside `h`, track inside `w`, for the WM's font
     metrics (take them from `test_wm_calendar.c`).
3. `wm_volview.c` (new), declared in `wm.h` next to the calendar's block:
   `volview_open(title_x, mx)` (reads `ace_audio_volume` and
   `ace_audio_speaker`; ENODEV → "No audio" mode), `volview_draw(id)`,
   `volview_press(x, y)`, `volview_motion(x, y)`, `volview_release(void)`,
   `volview_key(hid)` (each returns true when it must be drawn again). Draw
   with `bar_draw_frame`, the theme's menu colors; the knob and the filled
   part of the track in the menu's highlight color; the Speaker row with a
   check mark like a checked menu item.
4. `wm_barparts.c`: a new right-side part between Wi-Fi and the clock,
   titled with a speaker icon (12×14, built like the Wi-Fi icon, in the
   bar's text color): 0-3 waves from `wm_vol_waves`; an × instead of waves
   at volume 0 or on ENODEV; a headphones icon when the speaker is off. Poll
   volume and speaker every 2 s (`VOL_POLL_MS`, like `WIFI_POLL_MS`) and
   re-upload the icon only when what it shows changes. Its menu is a
   placeholder list like the clock's (the view replaces it).
5. `wm_menubar.c`: generalize `cal_active` into "which view owns the open
   drop-down" (none, calendar, volume), so the volume part opens
   `volview_open`'s rectangle and routes press/motion/release and keys to
   it, exactly where the calendar's are routed today. Keys: Left/Right,
   Home/End, Up/Down, Space/Enter to the view; Esc and F10 close as for the
   calendar. After the view changes the volume or speaker, refresh the bar
   icon at once (don't wait for the poll).
6. Tests:
   - Host: `test_wm_volume` (step 2). `make test`.
   - Board: `test/board/wm.t` / `wmtest` can't open bar drop-downs
     (no test drives the calendar either); keep the battery green: `make
     board-test BOARD_TEST_ARGS="wm.t audio.t"`, then the full battery once.
   - A screenshot (`kernel/tools/screenshot.py`) of the bar with the icon,
     for Andre to look at; the drop-down needs a click (by hand).
   - `.claude/COVERAGE.md`, "Checks by hand": the icon's waves follow
     `volume 0/20/50/90` within 2 s; `volume speaker off` shows headphones;
     the drop-down: click and drag on the slider (live loudness while a
     `pcmtest` plays, beep on release, none at 0), Speaker toggles the amp
     and the icon, F10 to it then Left/Right/Home/End/Up/Down/Space/Esc; on
     a board without audio (or `ENODEV`) only "No audio".
7. Docs (same commit):
   - `doc/user/apps/gui/wm.md`: the volume icon and its drop-down (with the
     keys), next to the clock and Wi-Fi sections.
   - `.claude/modules/apps/gui.md` Code map: `wm_volume.c`/`.h` (rules,
     host-tested), `wm_volview.c` (the drop-down), `wm_barparts.c`'s line
     gains the volume part.
8. Commit (`git add -A`, "WM: 11.8b volume button on the bar"), delete this
   plan file in the same commit, move 11.8 to Part 2 of `TASKS.md`. Push.

## Open

- The bar's right side grows by one title (with 9.14's desktop numbers and
  9.18 elsewhere): if the program's menus and the right-side titles overlap
  on the card's screen, note it in the commit message; no rule for that
  exists yet.
