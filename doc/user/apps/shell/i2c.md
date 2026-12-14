# i2c

The I2C bus from the shell.

## Synopsis

```
i2c scan
i2c read [-s HZ] ADDR [REG] COUNT
i2c write [-s HZ] ADDR BYTE...
```

## Description

- `i2c scan`: the address of every device that answers, one per line, in hex.
- `i2c read`: reads COUNT bytes from the device at ADDR and prints them in hex.
  With REG, that byte is written first (the register to start from), in the
  same transaction.
- `i2c write`: writes the bytes to the device at ADDR.

Numbers are C style: `0x68` is hex, `104` is decimal. `-s` sets the bus clock
(default 100 kHz, at most 400 kHz).

The kernel's own device, the clock chip at 0x68, is listed by `scan`, but
writing to it is refused. A transfer is at most 1024 bytes.

## Examples

```sh
i2c scan
i2c read 0x50 0x00 16
```

## Oddities

A missing device and a refusal to answer both give the same error. `scan` may
show phantom devices at 0x32 and 0x34 (see [Oddities](../../oddities.md)).

See also: [I2C Bus](../gui/i2cgui.md), the window version.
