# temp.h (driver)

Die temperature sensor: the ESP32-S3's internal sensor.

It reads warmer than the room (the chip heats itself), about +-2 C. The
sensor is installed and enabled on the first read and stays enabled.

Kernel-internal interface (not available to programs; programs use [`ace_temperature`](../../developer/ace/ace-sys.md#ace_temperature)). Functions return `esp_err_t` (`ESP_OK` or an error).

## Functions

- [`temp_read`](#temp_read)

## temp_read

### Synopsis

```c fragment
esp_err_t temp_read(int *tenths_c);
```

### Description

Read the temperature in tenths of a degree Celsius (415 = 41.5 C), range
-10..80 C. The first read installs and enables the sensor and logs one line
(`temp: sensor on, 41.5 C`). `ESP_ERR_INVALID_ARG` if `tenths_c` is `NULL`;
any other error is the ESP-IDF sensor's (logged with its name).
