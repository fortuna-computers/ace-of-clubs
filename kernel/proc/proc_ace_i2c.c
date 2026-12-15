// The Ace of Clubs calls of <ace/i2c.h>: the I2C bus driver (drivers/i2c.h)
// for programs, with the policy the driver leaves out: the standard's
// reserved addresses, a length limit, and the kernel's own devices refused.
#include <errno.h>
#include <stdbool.h>

#include "drivers/ds1307.h"
#include "drivers/i2c.h"
#include <ace/i2c.h>

_Static_assert(ACE_I2C_SPEED_MIN == I2C_SPEED_MIN && ACE_I2C_SPEED_MAX == I2C_SPEED_MAX,
               "ace/i2c.h speeds");

// Addresses whose devices belong to kernel drivers.
static const uint8_t kernel_owned[] = { DS1307_I2C_ADDRESS };

static bool is_kernel_owned(int addr)
{
    for (size_t i = 0; i < sizeof kernel_owned; i++)
        if (kernel_owned[i] == addr)
            return true;
    return false;
}

static int fail(esp_err_t err)
{
    switch (err) {
    case ESP_ERR_INVALID_STATE: errno = ENODEV;    break;   // no bus
    case ESP_ERR_INVALID_ARG:   errno = EINVAL;    break;
    case ESP_ERR_NOT_FOUND:     errno = ENXIO;     break;   // no answer, NACK
    case ESP_ERR_TIMEOUT:       errno = ETIMEDOUT; break;
    default:                    errno = EIO;       break;
    }
    return -1;
}

int proc_ace_i2c_transfer(int addr, uint32_t speed_hz, const void *tx, size_t txlen, void *rx,
                          size_t rxlen)
{
    if (speed_hz == 0)
        speed_hz = I2C_SPEED_STANDARD;
    if (addr < ACE_I2C_ADDR_MIN || addr > ACE_I2C_ADDR_MAX || txlen > ACE_I2C_LEN_MAX
        || rxlen > ACE_I2C_LEN_MAX) {
        errno = EINVAL;
        return -1;
    }
    if (is_kernel_owned(addr)) {
        errno = EACCES;
        return -1;
    }
    esp_err_t err = i2c_transfer((uint8_t)addr, speed_hz, tx, txlen, rx, rxlen);
    return err == ESP_OK ? 0 : fail(err);
}

int proc_ace_i2c_scan(uint8_t *found, int max)
{
    if (found == NULL && max > 0) {
        errno = EFAULT;
        return -1;
    }
    int n = 0;
    for (int addr = ACE_I2C_ADDR_MIN; addr <= ACE_I2C_ADDR_MAX; addr++) {
        esp_err_t err = i2c_probe((uint8_t)addr);
        if (err == ESP_ERR_INVALID_STATE)
            return fail(err);
        if (err != ESP_OK)
            continue;
        if (n < max)
            found[n] = (uint8_t)addr;
        n++;
    }
    return n;
}
