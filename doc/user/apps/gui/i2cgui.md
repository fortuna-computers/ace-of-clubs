# I2C Bus

## What it does

Scans the I2C bus and reads and writes device registers: the window version of
the [`i2c`](../shell/i2c.md) command. Start menu > Programming > I2C Bus, or
from a terminal:

```
i2cgui
```

## How to use it

### The window

On the left, the list of devices found and the **Scan** button. The bus is
scanned once when the window opens. The kernel's clock (0x68) is listed as
"0x68 (clock)". Picking a row fills the Address field.

On the right:

| Field | Meaning |
|---|---|
| Address | `0x08` to `0x77` |
| Speed | 10, 100 (default) or 400 kHz |
| Register | one byte sent before reading, `0x00` to `0xff`; empty sends none |
| Count | bytes to read, 1 to 1024 (default 16) |
| Bytes | bytes to write (one transaction), 1 to 1024 |

**Read** (or Enter in Register or Count) reads Count bytes into the hex view
below; its offsets start at 0, not at the register. **Write** (or Enter in
Bytes) sends the bytes to the Address, with no confirmation. The line at the
bottom shows the result or the error.

Numbers are C style: `0x50` is hex, `80` decimal. Bytes are separated by
spaces and/or commas (`0x10 0xff`, `16,255`); an empty item between commas is
skipped.

### Editing registers

After a Read **with a Register**, the hex view is editable (overwrite only:
Ins stays off, and a changed length is refused). The offset column then shows
register numbers. Nothing is sent while you type; the status line counts the
bytes changed and **Write changes** turns on. It writes each changed byte as
its own transaction (register, value), in ascending order, to the address,
speed and register of the last Read (not the fields), then reads the range
back. The status line names any byte that reads back different (up to four):
write-only and self-clearing registers do that. A write that fails stops
there (`Write stopped at register 0x12: ...`) and the view shows the read-back.

Only 8-bit registers are supported: changes at register 0x100 or above are
refused. Read and Scan ask `Discard N unwritten changes?` first. Closing the
window does not ask. A Read without a Register stays read-only.

### Errors

They only appear in the status line: `0x50: No such device or address` (nothing
answers), a timeout, or `0x68: Permission denied` (the kernel owns the clock;
set the time with Settings or `clock_settime`).

### Oddities

Phantom devices at 0x32 and 0x34 sometimes appear in a scan, from electrical
noise on the shared lines; Scan again.

See also: [`i2c`](../shell/i2c.md), [`<ace/i2c.h>`](../../../developer/ace/ace-i2c.md).
