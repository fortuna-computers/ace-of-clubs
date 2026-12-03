# ESP-IDF project file. The chip is not fixed here: the Makefile passes
# IDF_TARGET, so the same sources build for any ESP32 variant.
cmake_minimum_required(VERSION 3.16)

# Each subdirectory of kernel/ is a component (one per kernel module).
set(EXTRA_COMPONENT_DIRS kernel)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(fortuna7)
