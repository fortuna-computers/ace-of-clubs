# i2c.h (driver)

I2C bus driver: the one I2C bus (SDA GPIO 8, SCL GPIO 9), shared by the
kernel's drivers (the DS1307 clock) and by programs (<ace/i2c.h>).

Mechanism only: any 7-bit address may be used here. Which addresses
programs may not touch is the ace_i2c_* wrappers' policy (proc_ace_i2c.c).
Each call is one transaction, and transactions never interleave: a caller
waits while another's runs.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`i2c_init`](#i2c_init)
- [`i2c_probe`](#i2c_probe)
- [`i2c_transfer`](#i2c_transfer)

## Types and constants

```c fragment
#define I2C_SPEED_MIN       10000   // Hz; slower than any device needs
#define I2C_SPEED_STANDARD 100000   // Hz; every device can do it
#define I2C_SPEED_MAX      400000   // Hz; fast mode, the controller's limit here
```

## i2c_init

### Synopsis

```c fragment
esp_err_t i2c_init(void);
```

### Description

Set up the bus and its pins. Call once at boot, before any other call
(more calls do nothing).

## i2c_probe

### Synopsis

```c fragment
esp_err_t i2c_probe(uint8_t addr);
```

### Description

Does a device answer (ACK) at addr? ESP_OK if so, ESP_ERR_NOT_FOUND if
not, ESP_ERR_INVALID_STATE without i2c_init().

## i2c_transfer

### Synopsis

```c fragment
esp_err_t i2c_transfer(uint8_t addr, uint32_t speed_hz, const void *tx, size_t txlen,
                       void *rx, size_t rxlen);
```

### Description

One transaction with the device at addr (7 bits), at speed_hz: write the
txlen bytes of tx, then (with a repeated start) read rxlen bytes into rx.
Either length may be 0, not both. Takes as long as the bytes need, plus
a margin; a device stretching the clock longer gives ESP_ERR_TIMEOUT.
ESP_ERR_NOT_FOUND: no device answers at addr, or it refused a byte (NACK).
ESP_ERR_INVALID_ARG: addr over 0x7F, speed outside I2C_SPEED_MIN..MAX, both
lengths 0. ESP_ERR_INVALID_STATE without i2c_init().
