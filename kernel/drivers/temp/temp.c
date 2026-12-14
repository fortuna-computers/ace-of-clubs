// Die temperature sensor (kernel/drivers/temp.h).
#include "drivers/temp.h"

#include <math.h>

#include "driver/temperature_sensor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "temp";

static SemaphoreHandle_t lock;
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

    // The first call may race with another first call; create the mutex
    // inside a critical section.
    static portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
    taskENTER_CRITICAL(&guard);
    if (lock == NULL)
        lock = xSemaphoreCreateMutex();
    taskEXIT_CRITICAL(&guard);
    if (lock == NULL)
        return ESP_ERR_NO_MEM;

    xSemaphoreTake(lock, portMAX_DELAY);
    bool first = sensor == NULL;
    esp_err_t err = first ? start() : ESP_OK;
    float celsius = 0;
    if (err == ESP_OK) {
        err = temperature_sensor_get_celsius(sensor, &celsius);
        if (err != ESP_OK)
            ESP_LOGE(TAG, "read failed: %s", esp_err_to_name(err));
    }
    xSemaphoreGive(lock);
    if (err != ESP_OK)
        return err;

    *tenths_c = (int)lroundf(celsius * 10.0f);
    if (first)
        ESP_LOGI(TAG, "sensor on, %.1f C", celsius);
    return ESP_OK;
}
