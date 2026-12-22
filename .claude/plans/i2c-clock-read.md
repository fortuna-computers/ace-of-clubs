# Plan 18.20.2: programs may read the DS1307 and write its RAM

## Goal

Today every program transfer to 0x68 (the DS1307, the kernel's clock) fails with
EACCES (`kernel/proc/proc_ace_i2c.c:46`, table `kernel_owned[]` at :15). After this task,
programs may read any of its registers and write its 56 bytes of battery-backed RAM
(registers 0x08-0x3F). Writes to the time and control registers (0x00-0x07) are still
refused, and so is any transfer faster than 100 kHz. No API changes.

## Decisions

See drivers.md "Programs read the DS1307 and write its RAM (18.20.2)". What the code needs
beyond that entry:

- A host-safe policy module, new files `kernel/proc/proc_i2c_policy.h` / `.c` (no ESP-IDF
  headers), so the rule can be unit-tested on the host:
  ```c
  // A device the kernel owns: what programs may still do with it.
  struct proc_i2c_owned {
      uint8_t  addr;
      uint32_t speed_max;   // Hz; a faster transfer is EINVAL
      uint8_t  write_first; // registers programs may write: write_first..write_last
      uint8_t  write_last;  //   (write_first > write_last: none)
  };
  // 0 if programs may send these txlen bytes to addr at speed_hz, else an errno:
  // EINVAL (too fast for the device) or EACCES (a write outside its writable range).
  // Addresses not in the table: always 0.
  int proc_i2c_check(const struct proc_i2c_owned *owned, size_t n, int addr,
                     uint32_t speed_hz, const uint8_t *tx, size_t txlen);
  ```
  The rule: not owned → 0. `speed_hz > speed_max` → EINVAL (checked first, also for reads).
  `txlen <= 1` (a read, or a register pointer only) → 0. Otherwise `reg = tx[0]` and
  `last = reg + (txlen - 1) - 1`. Allowed only if `write_first <= write_last`,
  `reg >= write_first` and `last <= write_last`. Compute `last` in `size_t` so a 1024-byte
  write can't wrap around the comparison.
- The table stays in `proc_ace_i2c.c`, which includes `drivers/ds1307.h`:
  `{ DS1307_I2C_ADDRESS, DS1307_SPEED_MAX, DS1307_RAM_FIRST, DS1307_RAM_LAST }`.
  `proc_ace_i2c_transfer` calls `proc_i2c_check` where `is_kernel_owned` is now (after the
  range checks, so `speed_hz` is already 0 → 100 kHz), and `is_kernel_owned` goes away.
  `proc_ace_i2c_transfer` gets `tx` as `const void *`: cast it.
- New constants in `kernel/drivers/ds1307.h`, next to `DS1307_I2C_ADDRESS`:
  `DS1307_SPEED_MAX 100000` (the chip has no fast mode), `DS1307_RAM_FIRST 0x08` and
  `DS1307_RAM_LAST 0x3F`. If `ds1307.c` has its own `DS1307_SPEED`, define it from
  `DS1307_SPEED_MAX` rather than repeating 100000. Rewrite the header comment "programs may
  not use it" to state the new rule.
- Why only reads are safe on the time registers: `ds1307_get` sets the register pointer on
  every read (`kernel/drivers/ds1307/ds1307.c:40`), and the bus mutex makes each call one
  transaction (`drivers/i2c.h`), so a program moving the pointer can't disturb it.

## Steps

1. `proc_i2c_policy.h/.c` as above. Host test `kernel/proc/test/test_proc_i2c_policy.c`,
   registered in `test/host.mk` like `test_proc_shebang` (lines 218-220). Use a table with
   the DS1307 row. Cases:
   - an address not in the table, any bytes and speed: 0;
   - 0x68 read: txlen 0, and txlen 1 with tx[0] = 0x00, 0x07, 0x3F, 0xFF: 0;
   - 0x68 at 100000: 0; at 100001 and 400000: EINVAL, both for a read and for a RAM write;
   - RAM writes: `{0x08, x}`, `{0x3F, x}`, `{0x08, 56 bytes}`: 0;
   - refused writes: `{0x00, x}`, `{0x07, x}`, `{0x07, x, y}` (starts before the RAM),
     `{0x3F, x, y}` (would wrap to 0x00), `{0x08, 57 bytes}`, `{0x40, x}`, `{0xFF, x}`,
     and a 1024-byte write at 0x08: EACCES;
   - a row with no writable range (`write_first > write_last`): a read is 0, any write is EACCES.
2. Use it in `proc_ace_i2c.c`. Add the constants to `ds1307.h`. Add the new `.c` to
   `kernel/main/CMakeLists.txt` if sources are listed one by one there (check how
   `proc_shebang.c` is added).
3. `test/board/i2c.t`: rewrite the header comment (successful transfers are now
   checked). Replace the two "Permission denied" checks with:
   ```
   $ i2c read 0x68 0 7
   ~ ([0-9a-f]{2} ){6}[0-9a-f]{2}
   $ i2c write 0x68 0x08 0xa5
   $ i2c read 0x68 0x08 1
   a5
   $ i2c write 0x68 0x08 0x5a
   $ i2c read 0x68 0x08 1
   5a
   $ i2c write 0x68 0 0
   i2c: 0x68: Permission denied
   ? 1
   $ i2c write 0x68 0x3f 1 2
   i2c: 0x68: Permission denied
   ? 1
   $ i2c read -s 400000 0x68 0 1
   i2c: 0x68: Invalid argument
   ? 1
   ```
   Match the read line to how `i2c read` actually prints (`programs/sh/i2c/i2c.c`: lowercase
   hex, spaces, trailing space?) and to the `~` regex syntax of `test/board/README.md`. The
   end-of-file clock check stays. Run `make flash` and then
   `BOARD_TEST_ARGS="i2c" make board-test` (board-test does not flash).
4. Docs, in the same commit:
   - `doc/developer/ace/ace-i2c.md`: the EACCES line becomes the rule (reads allowed, writes
     only to 0x08-0x3F, at most 100 kHz or EINVAL). The RAM is 56 bytes shared by all
     programs, with no allocation or locking, and the kernel never uses it.
   - `sdk/include/ace/i2c.h`: the top comment and the EACCES/EINVAL lines to match.
   - `doc/user/apps/shell/i2c.md`: replace "writing to it is refused" with the rule. Add an
     example: `i2c read 0x68 0 7` (the time, in BCD).
   - `doc/user/apps/gui/i2cgui.md`: the errors paragraph. Editing 0x68's time registers
     stops with Permission denied, and its RAM can be edited.
   - `doc/developer/examples/ex-i2c.md`: the 0x68 sentence (lines 4-5).
   - `doc/internals/drivers/drv-ds1307.md`: the new constants. A register map: 0x00-0x06
     time (BCD), 0x07 control (square-wave pin), 0x08-0x3F RAM. Also say that the pointer
     wraps from 0x3F to 0x00.
   - `grep -rn "0x68\|EACCES" doc/ sdk/include programs/lualib` for any other place that
     says the clock is refused (`doc/developer/lua/lua-ace.md`?).
5. `.claude/`: in `modules/kernel/drivers.md` (I2C bus driver section), the errno line
   (EACCES/EINVAL now follow the table in `proc_i2c_policy`), the "Checked on the board"
   line (a successful transfer is checked now) and a Code map line for
   `proc/proc_i2c_policy.[ch]`. In `OPEN_QUESTIONS.md` "I2C details (task 10.1)":
   "only transfers to them are refused" becomes "reads and RAM writes allowed (18.20.2)".
   In "Documentation 12.2", fix the "(the RTC at 0x68 is EACCES for programs)" remark.
6. `make test`, build, flash, board run of `i2c.t`. Commit (delete this plan, move the
   TASKS row to `TASKS_DONE.md`).

## Tests

Host: step 1. Board: step 3 (`i2c.t`), plus a rerun of `/sys/tests/acetest` if it covers
I2C (`grep -n i2c programs/tests/acetest*`). By hand (COVERAGE "Checks by hand", optional):
in the I2C Bus window, read 0x68 register 0x08 count 8, edit a byte, Write changes.

## Open

- Nothing provisional. If the board shows the RAM write not reading back, check that a
  previous run didn't leave the chip halted (`date` still right at the end of `i2c.t`).
