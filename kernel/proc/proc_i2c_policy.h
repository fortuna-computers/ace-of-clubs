// What programs may do with the I2C devices the kernel owns. No ESP-IDF here, so the rule
// is unit-tested on the host (proc/test/test_proc_i2c_policy.c).
#pragma once

#include <stddef.h>
#include <stdint.h>

// A device the kernel owns: what programs may still do with it.
struct proc_i2c_owned {
    uint8_t  addr;
    uint32_t speed_max;   // Hz; a faster transfer is EINVAL
    uint8_t  write_first; // registers programs may write: write_first..write_last
    uint8_t  write_last;  //   (write_first > write_last: none)
};

// 0 if programs may send these txlen bytes to addr at speed_hz, else an errno: EINVAL (too
// fast for the device) or EACCES (a write outside its writable range). The first byte sent is
// the register the rest is written from. Addresses not in the table: always 0.
int proc_i2c_check(const struct proc_i2c_owned *owned, size_t n, int addr, uint32_t speed_hz,
                   const uint8_t *tx, size_t txlen);
