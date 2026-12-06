# Builds the sample program with the SDK's CMake recipe:
#   cmake -B build && cmake --build build      -> build/hello
# Then copy build/hello to the SD card and run it (/sd/hello).
cmake_minimum_required(VERSION 3.16)
project(hello NONE)
include(../ace-program.cmake)

# STACK_SIZE is here only to show the option: 8 KB (the default) is plenty.
ace_program(hello SOURCES hello.c STACK_SIZE 16384)
