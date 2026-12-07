// I2C bus driver over ESP-IDF's I2C master driver (driver/i2c_master.h).
//
// ESP-IDF talks to a device through a handle that fixes its address and
// speed. This driver keeps one handle per address, made on first use and
// remade when a caller asks for another speed, so callers only pass an
// address. One mutex covers the table and the transaction, so a handle is
// never removed while it is in use.
#include "drivers/i2c.h"

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "i2c";

#define PIN_SDA GPIO_NUM_8
#define PIN_SCL GPIO_NUM_9
#define ADDR_COUNT 128          // 7-bit addresses
#define PROBE_TIMEOUT_MS 50
#define MARGIN_MS 50            // on top of the time the bits take

typedef struct {
    i2c_master_dev_handle_t handle;
    uint32_t speed_hz;
} device_t;

static i2c_master_bus_handle_t bus;
static SemaphoreHandle_t lock;
static device_t devices[ADDR_COUNT];

esp_err_t i2c_init(void)
{
    if (bus != NULL)
        return ESP_OK;

    lock = xSemaphoreCreateMutex();
    if (lock == NULL)
        return ESP_ERR_NO_MEM;

    i2c_master_bus_config_t config = {
        .i2c_port = -1,   // any free I2C controller
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        // Devices' breakouts have their own pull-ups (to 3.3 V); these weak
        // internal ones only keep the lines high when nothing is plugged in.
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&config, &bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bus setup failed (SDA %d, SCL %d): %s", PIN_SDA, PIN_SCL,
                 esp_err_to_name(err));
        vSemaphoreDelete(lock);
        lock = NULL;
        bus = NULL;
        return err;
    }
    ESP_LOGI(TAG, "bus ready (SDA %d, SCL %d)", PIN_SDA, PIN_SCL);
    return ESP_OK;
}

esp_err_t i2c_probe(uint8_t addr)
{
    if (bus == NULL)
        return ESP_ERR_INVALID_STATE;
    if (addr >= ADDR_COUNT)
        return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_err_t err = i2c_master_probe(bus, addr, PROBE_TIMEOUT_MS);
    // After a probe times out ESP-IDF leaves the controller as it was, and
    // the probes after it go wrong; seen when a program loads meanwhile.
    if (err == ESP_ERR_TIMEOUT) {
        ESP_LOGW(TAG, "probe %02X timed out; resetting the bus and retrying", addr);
        i2c_master_bus_reset(bus);
        err = i2c_master_probe(bus, addr, PROBE_TIMEOUT_MS);
    }
    xSemaphoreGive(lock);
    // ESP_ERR_NOT_FOUND is a NACK (nothing there); anything else is the bus.
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND)
        ESP_LOGW(TAG, "probe %02X: %s", addr, esp_err_to_name(err));
    return err == ESP_OK ? ESP_OK : ESP_ERR_NOT_FOUND;
}

// The handle for addr at speed_hz, made or remade as needed. With the lock.
static esp_err_t device_for(uint8_t addr, uint32_t speed_hz, i2c_master_dev_handle_t *out)
{
    device_t *d = &devices[addr];
    if (d->handle != NULL && d->speed_hz != speed_hz) {
        esp_err_t err = i2c_master_bus_rm_device(d->handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "removing device %02X failed: %s", addr, esp_err_to_name(err));
            return err;
        }
        d->handle = NULL;
    }
    if (d->handle == NULL) {
        i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = addr,
            .scl_speed_hz = speed_hz,
        };
        esp_err_t err = i2c_master_bus_add_device(bus, &config, &d->handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "adding device %02X at %lu Hz failed: %s", addr,
                     (unsigned long)speed_hz, esp_err_to_name(err));
            d->handle = NULL;
            return err;
        }
        d->speed_hz = speed_hz;
    }
    *out = d->handle;
    return ESP_OK;
}

// Twice the time the bits take (9 clocks a byte, plus an address byte
// before the write and one before the read), plus a margin.
static int timeout_ms(uint32_t speed_hz, size_t txlen, size_t rxlen)
{
    uint64_t bits = (uint64_t)(txlen + rxlen + 2) * 9;
    return (int)(2 * bits * 1000 / speed_hz) + MARGIN_MS;
}

esp_err_t i2c_transfer(uint8_t addr, uint32_t speed_hz, const void *tx, size_t txlen,
                       void *rx, size_t rxlen)
{
    if (bus == NULL)
        return ESP_ERR_INVALID_STATE;
    if (addr >= ADDR_COUNT || speed_hz < I2C_SPEED_MIN || speed_hz > I2C_SPEED_MAX
        || (txlen == 0 && rxlen == 0) || (txlen > 0 && tx == NULL)
        || (rxlen > 0 && rx == NULL))
        return ESP_ERR_INVALID_ARG;

    int timeout = timeout_ms(speed_hz, txlen, rxlen);
    xSemaphoreTake(lock, portMAX_DELAY);
    i2c_master_dev_handle_t dev;
    esp_err_t err = device_for(addr, speed_hz, &dev);
    if (err == ESP_OK) {
        if (rxlen == 0)
            err = i2c_master_transmit(dev, tx, txlen, timeout);
        else if (txlen == 0)
            err = i2c_master_receive(dev, rx, rxlen, timeout);
        else
            err = i2c_master_transmit_receive(dev, tx, txlen, rx, rxlen, timeout);
    }
    xSemaphoreGive(lock);

    // ESP-IDF reports a NACK as an invalid response.
    if (err == ESP_ERR_INVALID_RESPONSE)
        err = ESP_ERR_NOT_FOUND;
    if (err != ESP_OK)
        ESP_LOGD(TAG, "device %02X: %s", addr, esp_err_to_name(err));
    return err;
}
