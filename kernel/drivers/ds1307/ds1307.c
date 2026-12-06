// DS1307 driver over the kernel's I2C bus (drivers/i2c.h). This file does
// the transfers; ds1307_regs.c turns registers into dates.
#include "drivers/ds1307.h"

#include <stdbool.h>

#include "drivers/i2c.h"
#include "esp_log.h"
#include "ds1307_regs.h"

static const char *TAG = "ds1307";

#define DS1307_SPEED I2C_SPEED_STANDARD   // the chip has no fast mode

static bool found;

esp_err_t ds1307_init(void)
{
    if (found)
        return ESP_OK;
    esp_err_t err = i2c_probe(DS1307_I2C_ADDRESS);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no DS1307 answers at I2C address %02X: %s", DS1307_I2C_ADDRESS,
                 esp_err_to_name(err));
        return ESP_ERR_NOT_FOUND;
    }
    found = true;
    ESP_LOGI(TAG, "DS1307 found at I2C address %02X", DS1307_I2C_ADDRESS);
    return ESP_OK;
}

esp_err_t ds1307_get(struct tm *t)
{
    if (!found)
        return ESP_ERR_INVALID_STATE;

    // One read from register 0: the chip latches the time when the transfer
    // starts, so the fields can't tick over midway.
    uint8_t first = 0;
    uint8_t regs[DS1307_REG_COUNT];
    esp_err_t err = i2c_transfer(DS1307_I2C_ADDRESS, DS1307_SPEED, &first, 1, regs, sizeof regs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "reading the time failed: %s", esp_err_to_name(err));
        return err;
    }
    if (!ds1307_regs_decode(regs, t)) {
        ESP_LOGW(TAG, "clock not set (registers %02X %02X %02X %02X %02X %02X %02X)",
                 regs[0], regs[1], regs[2], regs[3], regs[4], regs[5], regs[6]);
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

esp_err_t ds1307_set(const struct tm *t)
{
    // Register address 0 first, then the seven time registers.
    uint8_t message[1 + DS1307_REG_COUNT] = { 0 };
    if (!ds1307_regs_encode(t, message + 1))
        return ESP_ERR_INVALID_ARG;
    if (!found)
        return ESP_ERR_INVALID_STATE;

    esp_err_t err = i2c_transfer(DS1307_I2C_ADDRESS, DS1307_SPEED, message, sizeof message,
                                 NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "writing the time failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "set to %04d-%02d-%02d %02d:%02d:%02d", t->tm_year + 1900, t->tm_mon + 1,
             t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    return ESP_OK;
}
