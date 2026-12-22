# ace/i2c.h

The I2C bus (SDA on GPIO 8, SCL on GPIO 9), shared by every program and the kernel. Each call is **one whole transaction**: no other program's (or the kernel's) can come between its bytes, so a register write followed by a read is safe as one `ace_i2c_transfer`. The bus is machine-wide: nothing stops two programs from driving the same device.

The kernel's own device, the DS1307 clock at address 0x68, may be read (any register) and its 56 bytes of battery-backed RAM, registers 0x08-0x3F, written; a write to the time or control registers (0x00-0x07), or one that runs past 0x3F, is `EACCES` (set the time with `clock_settime`), and a transfer faster than 100 kHz is `EINVAL`. The RAM is shared by all programs, with no allocation or locking; the kernel does not use it. See also the [`i2c`](../../user/apps/shell/i2c.md) command. Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does. The window version is [I2C Bus](../../user/apps/gui/i2cgui.md).

Limits: addresses `ACE_I2C_ADDR_MIN` (0x08) to `ACE_I2C_ADDR_MAX` (0x77); clock `ACE_I2C_SPEED_MIN` (10 kHz) to `ACE_I2C_SPEED_MAX` (400 kHz); `ACE_I2C_LEN_MAX` (1024) bytes each way.

## Functions

- [`ace_i2c_transfer`](#ace_i2c_transfer)
- [`ace_i2c_scan`](#ace_i2c_scan)

## ace_i2c_transfer

### Synopsis

```c fragment
int ace_i2c_transfer(int addr, uint32_t speed_hz, const void *tx, size_t txlen,
                     void *rx, size_t rxlen);
```

### Description

With the device at `addr` (7 bits): writes `txlen` bytes from `tx` and then, with a repeated start, reads `rxlen` bytes into `rx`. Either length may be 0, not both.

### Parameters

- `addr`: the 7-bit address
- `speed_hz`: the clock for this transfer; 0 means 100 kHz
- `tx, txlen`: bytes to write
- `rx, rxlen`: where to read

### Return value

0, or -1 with `EINVAL` (address or speed out of range, both lengths 0, a length over the limit, the clock above 100 kHz), `EACCES` (a write to the clock's time or control registers), `ENXIO` (no device answers, or it refused a byte), `ETIMEDOUT` (the device held the clock too long), `ENODEV` (the bus did not start at boot) or `EIO`.

### Notes

Lua: `ace.i2c_transfer(addr, tx [, rxlen [, speed_hz]])` returns the bytes read as a string (see [`lua-ace.md`](../lua/lua-ace.md#i2c)).

## ace_i2c_scan

### Synopsis

```c fragment
int ace_i2c_scan(uint8_t *found, int max);
```

### Description

Finds the addresses where a device answers. Each address is probed up to 5 times
and listed when 3 of them answer, so that noise on the bus doesn't show as a
device.

### Parameters

- `found, max`: where to put the addresses, in order, and how many fit

### Return value

How many devices answered, which may be more than `max`; -1 with `ENODEV`.

### Notes

The kernel's devices are listed too.
