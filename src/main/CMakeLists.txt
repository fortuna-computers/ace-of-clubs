# main.c only boots the kernel; kernel modules are components in kernel/
# (added by the top CMakeLists.txt). Every ESP-IDF component the design needs is
# linked now (see doc/design.md, hardware table), so kernel code can use them
# without touching the build:
#   freertos, esp_psram            kernel core, 8 MB PSRAM
#   vfs, fatfs, sdmmc,
#   esp_driver_sdspi               file system: FAT on the SD card over SPI
#   esp_driver_spi                 Fortuna Graphics Card (SPI master)
#   esp_driver_i2s                 audio DAC
#   esp_driver_i2c                 real-time clock, external I/O
#   esp_driver_gpio                chip selects, interrupts
#   esp_driver_uart                serial terminal / kshell
#   esp_wifi, esp_netif, lwip,
#   esp_event, nvs_flash           networking (Wi-Fi keeps calibration in NVS)
idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES tty sd fs kshell
                       PRIV_REQUIRES freertos esp_psram
                                     vfs fatfs sdmmc esp_driver_sdspi
                                     esp_driver_spi esp_driver_i2s
                                     esp_driver_i2c esp_driver_gpio
                                     esp_driver_uart
                                     esp_wifi esp_netif lwip esp_event
                                     nvs_flash)
