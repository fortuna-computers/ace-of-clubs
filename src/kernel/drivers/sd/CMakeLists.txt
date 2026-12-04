# SD card: block-device driver over SPI3 (see doc/modules/kernel/drivers.md).
idf_component_register(SRCS "sd.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES sdmmc esp_driver_sdspi esp_driver_spi esp_driver_gpio log)
