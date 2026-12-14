# Plan 10.2: I2C GUI app (`/sys/i2cgui`)

## Goal

A window to scan the I2C bus and read and write device registers: the window
version of the `i2c` shell command (`doc/user/apps/shell/i2c.md`), on the
kernel's `<ace/i2c.h>` (`doc/developer/ace/ace-i2c.md`). C with the widget
library (`sdk/ui`), like `wificonf` and `calc`.

## Decisions

See `modules/apps/i2cgui.md` "I2C GUI app (10.2) planned". What the code
needs beyond it:

- Program `programs/i2cgui/`, installed as `/sys/i2cgui`; window title
  `"I2C"`, fixed size, no menus. Size it to fit the hex view at its natural
  width (`ui_hex_new(..., 0, 0)` fits a row of 79 cells plus the scroll bar)
  and the device list to its left; DEVELOP picks the pixels and records them
  in the module file's decision entry.
- Start menu: `programs/etc/start.menu`, `[Accessories]`, after Pixel Editor:
  `I2C Bus = /sys/i2cgui`.
- Usage: any argument prints `usage: i2cgui` to stderr, exit 2. No WM: the
  usual `i2cgui: can't reach the window manager: ...`, exit 1 (copy what
  `wificonf.c`/`calc.c` do).

### Layout (top to bottom, left to right)

- Left column: list box of devices, Scan button under it.
- Right column:
  - Address field (filled by selecting a list row; editable), Speed drop-down
    `10 kHz` / `100 kHz` / `400 kHz` (default 100).
  - Register field (empty = no register byte), Count field (default `16`),
    Read button.
  - The read-only `ui_hex` with the bytes read (offsets from 0; the widget has
    no base offset).
  - Bytes field, Write button.
- Status line (a label) across the bottom.

### Pure code: `i2cgui_text.[ch]` (host-tested, no `ui.h`)

Names are DEVELOP's; suggested shapes:

- `int ig_number(const char *text, long min, long max, long *out)`: C-style
  number (`strtol(.., 0)`), surrounding spaces allowed; 0 or -1. Same rule as
  `number()` in `programs/i2c/i2c.c:33`.
- `int ig_bytes(const char *text, uint8_t *out, int max)`: numbers 0..255
  separated by spaces and/or commas; returns the count, or -1 with a message
  index/text for the first bad token ("bad byte 'zz'"), or for none / more
  than `max`.
- `void ig_row(int addr, char *buf, size_t n)`: `0x50`; for `0x68`,
  `0x68 (kernel clock)`. (0x68: `ACE_I2C_KERNEL_ADDR` if the header has a
  name for it, else a local constant with a comment.)
- Status texts: `Found N devices.` (`Found 1 device.`, `No devices found.`),
  `Read N bytes from 0x50.`, `Read N bytes from 0x50 (register 0x10).`,
  `Wrote N bytes to 0x50.`, errors `0x50: <strerror>`, `Scan: <strerror>`,
  field errors `Address: 0x08 to 0x77.`, `Register: 0x00 to 0xff.`,
  `Count: 1 to 1024.`, `Bytes: ...`.

### Behavior

- Start: scan once. Scan: `ace_i2c_scan` into a `ACE_I2C_ADDR_MAX + 1`
  buffer, on the UI thread (OPEN_QUESTIONS "I2C GUI scan on the UI thread");
  refill the list, status line. Selecting a row fills the Address field.
- Read: validate address (`ACE_I2C_ADDR_MIN..MAX`), register (empty or
  0..255), count (1..`ACE_I2C_LEN_MAX`); `ace_i2c_transfer(addr, speed, &reg,
  reg ? 1 : 0, buf, count)`; on success `ui_hex_set_data`; on error keep the
  old bytes and say the error.
- Write: validate address and bytes (1..`ACE_I2C_LEN_MAX`);
  `ace_i2c_transfer(addr, speed, bytes, n, NULL, 0)`. No confirmation.
- Errors from the kernel (EACCES on 0x68, ENXIO, ETIMEDOUT, ...) only go to the
  status line; nothing is disabled in advance.
- Enter in the Register/Count fields acts as Read, in the Bytes field as
  Write (if the field widget gives an activate callback; skip otherwise).

## Steps

1. `programs/i2cgui/i2cgui_text.[ch]` and `programs/i2cgui/test/test_i2cgui.c`;
   add the host test to `make test` in `kernel/Makefile` (next to
   `test_wificonf`, line ~309).
2. `programs/i2cgui/i2cgui.c`: window, widgets, callbacks as above. Header
   comment in the style of `wificonf.c`.
3. Build: `kernel/main/rom.cmake`, `set(program_sources_i2cgui ${ACE_UI})`
   next to `calc` (line ~68), and whatever else adds a program folder to the
   ROM (follow how `calc` is listed).
4. Start menu entry (above).
5. Board test `test/board/i2cgui.t`, modeled on `test/board/wificonf.t`:
   usage (exit 2), no WM (exit 1), `ls /sys/i2cgui`, then start the WM, spawn
   `i2cgui`, `wm list` shows `"I2C"`, kill, `wm list` shows 0 windows, the WM
   refused nothing, card back in terminal mode. Add it to
   `.claude/COVERAGE.md` (and list by hand: scanning with a device, read,
   write, the 0x68 error, the look).
6. Docs (same commit): new `doc/user/apps/gui/i2cgui.md` (what it does, the
   fields, number syntax, the 0x68 refusal, phantom devices at 0x32/0x34 →
   Oddities); link it from `doc/user/apps/gui/README.md` and the tree in
   `doc/README.md` (after Calculator's line, ~25); "See also" from
   `doc/user/apps/shell/i2c.md` and `doc/developer/ace/ace-i2c.md`.
7. Module file `.claude/modules/apps/i2cgui.md`: add the Code map (file →
   one-line purpose) and update the decision entry to "as built" (window size,
   anything that changed). Delete this plan; update the `TASKS.md` row.

## Tests

Host (`test_i2cgui.c`):
- `ig_number`: `0x50`, `80`, ` 0x50 `, `0x`, `50x`, empty, `-1`, below min,
  above max, `0x7fffffffffffffff` (overflow).
- `ig_bytes`: `0x10 0xff`, `0x10,0xff`, `0x10, 0xff`, `16`, trailing comma,
  double comma (error or skip: pick, test, and note it in the page), `256`,
  `zz`, empty, exactly `max`, `max + 1`.
- `ig_row`: `0x08`, `0x50`, `0x68 (kernel clock)`, `0x77`.
- Status texts: 0 / 1 / N devices; read with and without register; write;
  one errno text.

Board: `i2cgui.t` (step 5). Full battery not needed beyond `make test` and
`BOARD_TEST_ARGS="i2cgui"` plus `boot.t` (it lists `/sys/doc/user/apps/gui`).

## Open

- Scan on the UI thread (OPEN_QUESTIONS "I2C GUI scan on the UI thread").
- Hex offsets start at 0, not at the register; a base offset for `ui_hex`
  would be a widget interface change (Andre's call), not part of this task.
- Live register map with in-place editing: task 10.3 (after 9.16a2).
