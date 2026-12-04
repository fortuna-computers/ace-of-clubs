# ESP-IDF project file. The chip is not fixed here: the Makefile passes
# IDF_TARGET, so the same sources build for any ESP32 variant.
cmake_minimum_required(VERSION 3.16)

# Each subdirectory of kernel/ is a component (one per kernel module);
# hardware drivers are grouped one level down, in kernel/drivers/.
set(EXTRA_COMPONENT_DIRS kernel kernel/drivers)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(fortuna7)
