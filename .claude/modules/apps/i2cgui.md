# I2C GUI app (`/sys/i2cgui`, task 10.2)

The window version of the `i2c` command: scan the bus, read and write device
registers. C with the widget library, on `<ace/i2c.h>`. Behavior: 
`doc/user/apps/gui/i2cgui.md` (written by 10.2's DEVELOP).

## Code map

(Added by 10.2's DEVELOP.)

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

## Open

- Scan on the UI thread: OPEN_QUESTIONS "I2C GUI scan on the UI thread".
