# ESP-IDF project file. The chip is not fixed here: the Makefile passes
# IDF_TARGET, so the same sources build for any ESP32 variant.
#
# The whole firmware is one component, main/ (ESP-IDF needs at least one):
# its CMakeLists.txt lists every kernel module folder.
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ace-of-clubs)
