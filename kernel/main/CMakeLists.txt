# The firmware's only component: main.c boots the kernel, and every kernel
# module is built from its folder in kernel/ (all .c files in each folder;
# host tests live in test/ subfolders, so they are not picked up).
#
# Public module interfaces are the headers directly in kernel/ and
# kernel/drivers/, included as "fs.h", "drivers/tty.h". Headers inside a
# module's folder are private to it: by convention, not enforced by the build.
# User programs live in the programs/ folder and are built by rom.cmake.
#
# Every ESP-IDF component the design needs is linked now (see .claude/design.md,
# hardware table), so kernel code can use them without touching the build:
#   freertos, esp_psram            kernel core, 8 MB PSRAM
#   vfs, fatfs, sdmmc,
#   esp_driver_sdspi               file system: FAT on the SD card over SPI
#   esp_driver_spi                 Fortuna Graphics Card (SPI master)
#   esp_driver_i2s                 audio DAC
#   esp_driver_i2c                 I2C bus: real-time clock, programs
#   esp_driver_gpio                chip selects, interrupts
#   esp_driver_tsens               die temperature (drivers/temp)
#   esp_driver_uart                serial terminal / kshell
#   esp_driver_usb_serial_jtag     debug input on the USB port (TTY_USB_INPUT)
#   esp_wifi, esp_netif, lwip,
#   esp_event, nvs_flash           networking (Wi-Fi keeps calibration in NVS)
#   mbedtls                        TLS for programs (net/net_tls.c), CA bundle
#   hal, soc, log                  kshell memory inspection, logging
#   esp_app_format, spi_flash,
#   heap                           kshell boot banner: version, flash and RAM sizes
#   bootloader_support             ace_mem_parts: the app image's header format
#   espressif__elf_loader          loader: programs from /sys (managed component,
#                                  main/idf_component.yml)
idf_component_register(SRC_DIRS "."
                                "../audio"
                                "../clock"
                                "../config"
                                "../drivers/ds1307"
                                "../drivers/gpu"
                                "../drivers/i2c"
                                "../drivers/i2s_out"
                                "../drivers/sd"
                                "../drivers/temp"
                                "../drivers/tty"
                                "../file"
                                "../fs"
                                "../gfx"
                                "../ipc"
                                "../kshell"
                                "../lib"
                                "../loader"
                                "../mem"
                                "../net"
                                "../proc"
                                "../../sdk/fortuna_client"   # the card's client library, vendored
                       INCLUDE_DIRS ".."
                       PRIV_INCLUDE_DIRS "../../sdk/include"   # termios.h, shared with programs
                                         "../../sdk/fortuna_client"
                       PRIV_REQUIRES freertos esp_psram esp_common esp_rom
                                     vfs fatfs sdmmc esp_driver_sdspi
                                     esp_driver_spi esp_driver_i2s
                                     esp_driver_i2c esp_driver_gpio esp_driver_tsens
                                     esp_driver_uart esp_driver_usb_serial_jtag
                                     esp_wifi esp_netif lwip esp_event
                                     nvs_flash hal soc log
                                     esp_app_format spi_flash heap mbedtls
                                     bootloader_support
                                     espressif__elf_loader)

# ROM disk (/sys) with its programs, and the loader's symbol table.
include("${CMAKE_CURRENT_LIST_DIR}/rom.cmake")

# Build time for kshell's boot banner (kernel/kshell/kshell_build.h). The
# file depends on the kernel's own sources and headers (not the host tests), so
# it is rewritten only when one of them changed: a build with no kernel change,
# or one that only changed a program, neither recompiles it nor relinks the
# firmware. (Depending on the component's objects instead is a dependency cycle:
# CMake makes a generated source an order dependency of all of them.)
# build_time.cmake keeps the file as it is if the minute has not changed.
set(build_time_c "${CMAKE_CURRENT_BINARY_DIR}/build_time.c")
file(GLOB_RECURSE kernel_stamp_files CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_LIST_DIR}/../*.c" "${CMAKE_CURRENT_LIST_DIR}/../*.h")
list(FILTER kernel_stamp_files EXCLUDE REGEX "/(build|test|tools)/")
add_custom_command(OUTPUT "${build_time_c}"
    COMMAND ${CMAKE_COMMAND} -D "OUT=${build_time_c}" -P "${CMAKE_CURRENT_LIST_DIR}/build_time.cmake"
    DEPENDS ${kernel_stamp_files} "${CMAKE_CURRENT_LIST_DIR}/build_time.cmake"
    COMMENT "Stamping the build time"
    VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE "${build_time_c}")
