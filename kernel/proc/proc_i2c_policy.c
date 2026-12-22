#include "proc_i2c_policy.h"

#include <errno.h>

int proc_i2c_check(const struct proc_i2c_owned *owned, size_t n, int addr, uint32_t speed_hz,
                   const uint8_t *tx, size_t txlen)
{
    for (size_t i = 0; i < n; i++) {
        const struct proc_i2c_owned *o = &owned[i];
        if (o->addr != addr)
            continue;
        if (speed_hz > o->speed_max)
            return EINVAL;
        if (txlen <= 1)   // a read, or only the register pointer
            return 0;
        size_t first = tx[0];
        size_t last = first + (txlen - 1) - 1;   // size_t: a long write can't wrap around
        if (o->write_first > o->write_last || first < o->write_first || last > o->write_last)
            return EACCES;
        return 0;
    }
    return 0;
}
