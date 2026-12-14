// Die temperature sensor: the ESP32-S3's internal sensor.
//
// It reads warmer than the room (the chip heats itself), about +-2 C. The
// sensor is installed and enabled on the first read and stays enabled.
#pragma once

#include "esp_err.h"

// Read the temperature in tenths of a degree Celsius (415 = 41.5 C), range
// -10..80 C. ESP_ERR_INVALID_ARG if tenths_c is NULL; any other error is the
// ESP-IDF sensor's (logged with its name).
esp_err_t temp_read(int *tenths_c);
