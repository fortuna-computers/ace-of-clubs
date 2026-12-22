// Ace of Clubs: the I2C bus (SDA GPIO 8, SCL GPIO 9), shared by every
// program and the kernel. Every call returns -1 and sets errno on failure.
//
// Each call is one whole transaction: no other program's (or the kernel's)
// can come between its bytes, so a register write followed by a read is
// safe as one ace_i2c_transfer. Machine-wide: nothing stops two programs
// from driving the same device.
//
// The kernel's own device, the DS1307 clock at 0x68: any register may be read, and its RAM
// (0x08-0x3F, shared by all programs) written. Writing its time and control registers is
// refused (EACCES; set the time with clock_settime instead), and it takes 100 kHz at most.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define ACE_I2C_ADDR_MIN  0x08     // 0x00..0x07 and 0x78..0x7F are reserved
#define ACE_I2C_ADDR_MAX  0x77     //   by the I2C standard
#define ACE_I2C_SPEED_MIN 10000    // Hz
#define ACE_I2C_SPEED_MAX 400000   // Hz (fast mode)
#define ACE_I2C_LEN_MAX   1024     // bytes each way in one transfer

// With the device at addr (7 bits): write txlen bytes from tx, then, with a
// repeated start, read rxlen bytes into rx. Either length may be 0, not
// both. speed_hz is the clock for this transfer; 0 means 100 kHz (standard
// mode, which every device does).
// EINVAL: addr outside ACE_I2C_ADDR_MIN..MAX, speed outside
// ACE_I2C_SPEED_MIN..MAX, both lengths 0, a length over ACE_I2C_LEN_MAX, or
// 0x68 above 100 kHz. EACCES: a write to 0x68 outside its RAM. ENXIO: no device answers at addr, or it
// refused a byte. ETIMEDOUT: the device held the clock too long. ENODEV:
// the bus did not start at boot. EIO: other bus errors.
int ace_i2c_transfer(int addr, uint32_t speed_hz, const void *tx, size_t txlen, void *rx,
                     size_t rxlen);

// The addresses (ACE_I2C_ADDR_MIN..MAX) where a device answers, in order,
// into found (at most max of them). Returns how many answered, which may be
// more than max. The kernel's devices are listed too. ENODEV: as above.
int ace_i2c_scan(uint8_t *found, int max);
