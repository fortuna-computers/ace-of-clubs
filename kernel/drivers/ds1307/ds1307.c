// DS1307 driver over ESP-IDF's I2C master driver. This file owns the bus,
// the pins and the transfers; ds1307_regs.c turns registers into dates.
//
// The RTC is the only I2C device so far, so it owns the bus. When the
// external I/O port arrives, the bus moves out into its own module.
#include "drivers/ds1307.h"

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "ds1307_regs.h"

static const char *TAG = "ds1307";

#define PIN_SDA     GPIO_NUM_8
#define PIN_SCL     GPIO_NUM_9
#define DS1307_ADDRESS 0x68
#define DS1307_SPEED   100000   // the DS1307 only does standard mode, 100 kHz
#define TIMEOUT_MS  50

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t chip;

esp_err_t ds1307_init(void)
{
    if (chip != NULL)
        return ESP_OK;

    if (bus == NULL) {
        i2c_master_bus_config_t bus_config = {
            .i2c_port = -1,   // any free I2C controller
            .sda_io_num = PIN_SDA,
            .scl_io_num = PIN_SCL,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            // The chip's breakout has its own pull-ups; these weak internal
            // ones only keep the lines high if it is unplugged.
            .flags.enable_internal_pullup = true,
        };
        esp_err_t err = i2c_new_master_bus(&bus_config, &bus);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2C bus setup failed: %s", esp_err_to_name(err));
            return err;
        }
    }

    esp_err_t err = i2c_master_probe(bus, DS1307_ADDRESS, TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no DS1307 answers at I2C address %02X (SDA %d, SCL %d): %s",
                 DS1307_ADDRESS, PIN_SDA, PIN_SCL, esp_err_to_name(err));
        return ESP_ERR_NOT_FOUND;
    }

    i2c_device_config_t device = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = DS1307_ADDRESS,
        .scl_speed_hz = DS1307_SPEED,
    };
    err = i2c_master_bus_add_device(bus, &device, &chip);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "adding the DS1307 to the bus failed: %s", esp_err_to_name(err));
        chip = NULL;
        return err;
    }
    ESP_LOGI(TAG, "DS1307 found at I2C address %02X", DS1307_ADDRESS);
    return ESP_OK;
}

esp_err_t ds1307_get(struct tm *t)
{
    if (chip == NULL)
        return ESP_ERR_INVALID_STATE;

    // One read from register 0: the chip latches the time when the transfer
    // starts, so the fields can't tick over midway.
    uint8_t first = 0;
    uint8_t regs[DS1307_REG_COUNT];
    esp_err_t err = i2c_master_transmit_receive(chip, &first, 1, regs, sizeof regs, TIMEOUT_MS);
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
    if (chip == NULL)
        return ESP_ERR_INVALID_STATE;

    esp_err_t err = i2c_master_transmit(chip, message, sizeof message, TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "writing the time failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "set to %04d-%02d-%02d %02d:%02d:%02d", t->tm_year + 1900, t->tm_mon + 1,
             t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    return ESP_OK;
}
