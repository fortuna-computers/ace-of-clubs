# The firmware's only component: main.c boots the kernel, and every kernel
# module is built from its folder in ../kernel (all .c files in each folder;
# host tests live in test/ subfolders, so they are not picked up).
#
# Public module interfaces are the headers directly in kernel/ and
# kernel/drivers/, included as "fs.h", "drivers/tty.h". Headers inside a
# module's folder are private to it: by convention, not enforced by the build.
#
# Every ESP-IDF component the design needs is linked now (see doc/design.md,
# hardware table), so kernel code can use them without touching the build:
#   freertos, esp_psram            kernel core, 8 MB PSRAM
#   vfs, fatfs, sdmmc,
#   esp_driver_sdspi               file system: FAT on the SD card over SPI
#   esp_driver_spi                 Fortuna Graphics Card (SPI master)
#   esp_driver_i2s                 audio DAC
#   esp_driver_i2c                 real-time clock, external I/O
#   esp_driver_gpio                chip selects, interrupts
#   esp_driver_uart                serial terminal / kshell
#   esp_driver_usb_serial_jtag     debug input on the USB port (TTY_USB_INPUT)
#   esp_wifi, esp_netif, lwip,
#   esp_event, nvs_flash           networking (Wi-Fi keeps calibration in NVS)
#   hal, soc, log                  kshell memory inspection, logging
#   esp_app_format, spi_flash,
#   heap                           kshell boot banner: version, flash and RAM sizes
idf_component_register(SRC_DIRS "."
                                "../kernel/drivers/sd"
                                "../kernel/drivers/tty"
                                "../kernel/fs"
                                "../kernel/kshell"
                       INCLUDE_DIRS "../kernel"
                       PRIV_REQUIRES freertos esp_psram esp_common
                                     vfs fatfs sdmmc esp_driver_sdspi
                                     esp_driver_spi esp_driver_i2s
                                     esp_driver_i2c esp_driver_gpio
                                     esp_driver_uart esp_driver_usb_serial_jtag
                                     esp_wifi esp_netif lwip esp_event
                                     nvs_flash hal soc log
                                     esp_app_format spi_flash heap)
