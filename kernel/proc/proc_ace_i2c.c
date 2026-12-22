// The Ace of Clubs calls of <ace/i2c.h>: the I2C bus driver (drivers/i2c.h)
// for programs, with the policy the driver leaves out: the standard's
// reserved addresses, a length limit, and limits on the kernel's own devices (proc_i2c_policy).
#include <errno.h>

#include "drivers/ds1307.h"
#include "drivers/i2c.h"
#include "proc_i2c_policy.h"
#include <ace/i2c.h>

_Static_assert(ACE_I2C_SPEED_MIN == I2C_SPEED_MIN && ACE_I2C_SPEED_MAX == I2C_SPEED_MAX,
               "ace/i2c.h speeds");

// Devices that belong to kernel drivers. The DS1307: read anything, write only its RAM.
static const struct proc_i2c_owned kernel_owned[] = {
    { DS1307_I2C_ADDRESS, DS1307_SPEED_MAX, DS1307_RAM_FIRST, DS1307_RAM_LAST },
};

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
    int refused = proc_i2c_check(kernel_owned, sizeof kernel_owned / sizeof kernel_owned[0], addr,
                                 speed_hz, (const uint8_t *)tx, txlen);
    if (refused != 0) {
        errno = refused;
        return -1;
    }
    esp_err_t err = i2c_transfer((uint8_t)addr, speed_hz, tx, txlen, rx, rxlen);
    return err == ESP_OK ? 0 : fail(err);
}

// A single probe can't be trusted: ESP-IDF calls any ending but a NACK or a
// timeout "found", and with Wi-Fi on noise looks like a device now and then
// (18.20.1). An address counts when SCAN_HITS of up to SCAN_PROBES answer.
#define SCAN_PROBES 5
#define SCAN_HITS 3

// ESP_OK when addr answers by majority, ESP_ERR_NOT_FOUND when not; stops as
// soon as the vote is decided.
static esp_err_t scan_address(uint8_t addr)
{
    int hits = 0, misses = 0;
    while (hits < SCAN_HITS && misses <= SCAN_PROBES - SCAN_HITS) {
        esp_err_t err = i2c_probe(addr);
        if (err == ESP_ERR_INVALID_STATE)
            return err;
        if (err == ESP_OK)
            hits++;
        else
            misses++;
    }
    return hits == SCAN_HITS ? ESP_OK : ESP_ERR_NOT_FOUND;
}

int proc_ace_i2c_scan(uint8_t *found, int max)
{
    if (found == NULL && max > 0) {
        errno = EFAULT;
        return -1;
    }
    int n = 0;
    for (int addr = ACE_I2C_ADDR_MIN; addr <= ACE_I2C_ADDR_MAX; addr++) {
        esp_err_t err = scan_address((uint8_t)addr);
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
