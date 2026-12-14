# Plan 10.3b: editing registers in the I2C GUI app

Needs: 10.2 (`i2cgui`), 9.16a2 (`ui_hex` editing: `ui_hex_set_readonly`,
`ui_hex_set_insert`, `UI_CHANGED` per user edit), 10.3a (`ui_hex_set_base`).
Check first: `grep -n "ui_hex_set_readonly\|ui_hex_set_base" sdk/ui/ui.h` and
`ls programs/i2cgui/`; if any is missing, stop.

## Goal

After a Read with a register, the hex view is editable; "Write changes" writes
the bytes that differ from what was read, then reads the range back.

## Decisions

See `modules/apps/i2cgui.md` "I2C GUI register editing (10.3) planned". What
the code needs:

- State kept from the last successful Read: `addr`, `speed`, `reg` (or none),
  `count`, and `orig[ACE_I2C_LEN_MAX]` (the bytes as read).
- The hex view: `ui_hex_set_base(hex, reg)` on a Read with a register (0
  without); `ui_hex_set_readonly(hex, no register)`; insert off.
- Pure, in `i2cgui_text.[ch]`:
  `int ig_changes(const uint8_t *old, const uint8_t *now, size_t n, uint16_t *out)`:
  the offsets that differ, ascending; returns the count. Plus the status texts:
  `N bytes changed (not written).` (`1 byte changed ...`), `Wrote N bytes.`,
  `Wrote N bytes; M read back different (0x12, 0x15).` (list up to 4, then
  `...`), `Write stopped at register 0x12: <strerror>.`,
  `Discard N unwritten changes?`.
- Register + offset must stay under 0x100: a Read whose register + count
  passes 0xFF is still allowed (the device decides), but Write changes refuses
  offsets whose register would pass 0xFF: `Register 0x100 and up can't be
  written (8-bit registers).`.

### Behavior

- `UI_CHANGED` on the hex view: length differs from `count` → status
  `Length changed: press Read.` and Write changes disabled; else
  `ig_changes` → enable Write changes when > 0, status line text.
- `UI_HEX_CURSOR`: if `ui_hex_insert(hex)`, `ui_hex_set_insert(hex, false)`.
- Write changes: for each changed offset `i`, `ace_i2c_transfer(addr, speed,
  (uint8_t[]){reg + i, now[i]}, 2, NULL, 0)`; stop at the first error. Then
  read back `count` bytes from `reg` (one transfer), `ui_hex_set_data` +
  `orig` = the read (both even after a stopped write), compare with what was
  written for the mismatch list. Uses the stored addr/speed/reg, not the
  fields.
- Read and Scan with changes pending: `ui_message_box_run` Yes/No
  `Discard N unwritten changes?`; No cancels. Window close: not asked
  (provisional, same rule as the plan's Open).
- Undo is the widget's; after a write, `orig` is the read-back, so undoing
  makes a change again.

## Steps

1. `ig_changes` and the texts in `i2cgui_text.[ch]`; host tests.
2. `i2cgui.c`: state, the Write changes button (beside Read or under the hex
   view; keep the window size from 10.2 if it fits), callbacks as above.
3. Docs: `doc/user/apps/gui/i2cgui.md` "Editing registers": editable only
   after a Read with a register, overwrite only, Write changes, one write per
   byte, read-back and why it may differ (status, write-only and
   self-clearing registers), 8-bit registers only.
4. Module file: Code map (if new files), decision entry to "as built".
   `TASKS.md`: mark 10.3b done; delete this plan.

## Tests

Host (`test_i2cgui.c`):
- `ig_changes`: none, one, first and last byte, all, n = 0, n = 1024.
- Texts: 1 vs N bytes; mismatch list of 1, 4, 5 (`...`); stop text.

Board: `i2cgui.t` unchanged (smoke). By hand (add to COVERAGE "Checks by
hand"): edit a byte of an EEPROM or a sensor's config register, Write changes,
read back; Ins key stays overwrite; discard prompt on Read; 0x68 write
refused with EACCES in the status line.

## Open

- Closing the window with unwritten changes doesn't ask.
- 16-bit register addresses (24C32 and up): not supported (module file Open).
