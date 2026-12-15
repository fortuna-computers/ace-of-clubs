// Die temperature sensor (kernel/drivers/temp.h).
#include "drivers/temp.h"

#include <math.h>

#include "driver/temperature_sensor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "temp";

static SemaphoreHandle_t lock;               // created on the first read
static temperature_sensor_handle_t sensor;   // NULL until the first read

// Install and enable the sensor. Called with the lock held.
static esp_err_t start(void)
{
    temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    esp_err_t err = temperature_sensor_install(&cfg, &sensor);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "install failed: %s", esp_err_to_name(err));
        sensor = NULL;
        return err;
    }
    err = temperature_sensor_enable(sensor);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "enable failed: %s", esp_err_to_name(err));
        temperature_sensor_uninstall(sensor);
        sensor = NULL;
    }
    return err;
}

esp_err_t temp_read(int *tenths_c)
{
    if (tenths_c == NULL)
        return ESP_ERR_INVALID_ARG;

    // The first call may race with another first call: each creates a mutex
    // and publishes it with a compare-and-swap; the loser deletes its own.
    // (No FreeRTOS call may run inside a critical section.)
    SemaphoreHandle_t cur = __atomic_load_n(&lock, __ATOMIC_ACQUIRE);
    if (cur == NULL) {
        SemaphoreHandle_t mine = xSemaphoreCreateMutex();
        if (mine == NULL)
            return ESP_ERR_NO_MEM;
        if (__atomic_compare_exchange_n(&lock, &cur, mine, false, __ATOMIC_ACQ_REL,
                                        __ATOMIC_ACQUIRE))
            cur = mine;
        else
            vSemaphoreDelete(mine);
    }

    xSemaphoreTake(cur, portMAX_DELAY);
    bool first = sensor == NULL;
    esp_err_t err = first ? start() : ESP_OK;
    float celsius = 0;
    if (err == ESP_OK) {
        err = temperature_sensor_get_celsius(sensor, &celsius);
        if (err != ESP_OK)
            ESP_LOGE(TAG, "read failed: %s", esp_err_to_name(err));
    }
    xSemaphoreGive(cur);
    if (err != ESP_OK)
        return err;

    *tenths_c = (int)lroundf(celsius * 10.0f);
    if (first)
        ESP_LOGI(TAG, "sensor on, %.1f C", celsius);
    return ESP_OK;
}
