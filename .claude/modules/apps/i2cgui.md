# I2C GUI app (`/sys/i2cgui`, task 10.2)

The window version of the `i2c` command: scan the bus, read and write device
registers. C with the widget library, on `<ace/i2c.h>`. Behavior: 
`doc/user/apps/gui/i2cgui.md` (written by 10.2's DEVELOP).

## Code map

- `programs/wm/i2cgui/i2cgui.c`: the window (`/sys/wm/i2cgui`): widgets, Scan/Read/Write on `<ace/i2c.h>`.
- `programs/wm/i2cgui/i2cgui_text.[ch]`: number and byte-list parsing, list rows, status texts (no `ui.h`).
- `programs/wm/i2cgui/test/test_i2cgui.c`: host test of the text code (`test/host.mk`).
- `test/board/i2cgui.t`: usage, no WM, the window's title in `wm list`.

## Decisions

- **2026-12-14, I2C GUI app (10.2) planned.** A C program on `sdk/ui`
  (`/sys/i2cgui`, Start menu Accessories "I2C Bus"; the CLI keeps `i2c`): one
  window with a device list and Scan (scans once at start), an editable
  Address field filled by the list, Speed drop-down 10/100/400 kHz (default
  100), Register (optional) + Count (default 16, up to 1024) + Read into a
  read-only `ui_hex`, a Bytes field + Write (no confirmation), a status line
  for results and errors. 0x68 is listed as "(kernel clock)" and its EACCES
  shows like any other error; no table of device names. Why: C is ready now
  (no Lua `i2c` binding); the form matches the `i2c` command and today's
  widgets (`ui_hex` can't edit yet); a live register map assumes 8-bit
  registers and side-effect-free reads, so it waits as task 10.3 after
  9.16a2. Andre's choices; plan `.claude/plans/i2c-gui.md`.
- **2026-12-14, I2C GUI register editing (10.3) planned.** No separate map
  view: 10.2's form becomes editable. After a Read with a register, the hex
  view takes overwrite edits (insert kept off); "Write changes" writes each
  changed byte as its own `[reg, value]` transaction (devices don't all
  auto-increment), in ascending order, to the address/speed/register of the
  last Read (not the fields), then reads the range back and names the bytes
  that differ. Read/Scan with pending changes ask Yes/No. The offset column
  shows register numbers through a new widget call `ui_hex_set_base` (10.3a:
  only the column, positions stay 0-based). Why: explicit writes are safer on
  real hardware than write-per-keystroke (`UI_CHANGED` fires on the first
  digit), and reading a whole map on select can trigger read side effects
  (FIFOs, self-clearing flags); a base keeps edits from landing on the wrong
  register. Andre's choices; plans `ui-hex-base.md`, `i2c-gui-edit.md`.

- **2026-12-14, I2C GUI app (10.2) as built.** Installed as `/sys/wm/i2cgui`
  (not `/sys/i2cgui`: ROM layout 1.7); window "I2C", 680x330, fixed; list 150 px
  wide at the left, hex view at its natural width (offsets from 0). Double
  commas in Bytes are skipped, the status line shows field errors as planned.
- **2026-12-14, I2C GUI register editing (10.3b) as built.** `ig_changes` and
  the edit texts in `i2cgui_text.[ch]`; "Write changes" sits in the Bytes row
  (Write narrowed, window unchanged). Read-back mismatches are listed by
  register number. If the read-back itself fails the view keeps the edits.
  Closing with unwritten changes doesn't ask.

## Open

- Scan on the UI thread: OPEN_QUESTIONS "I2C GUI scan on the UI thread".
- 16-bit register addresses (EEPROMs 24C32 and up) are not supported; registers are 8-bit.
