# Builds the sample program and Lua C module with the SDK's CMake recipe:
#   cmake -B build && cmake --build build      -> build/hello, build/hellomod.so
# Then copy build/hello to the SD card and run it (/sd/hello), and
# build/hellomod.so to /sd/lib/lua/ (require "hellomod" in lua).
cmake_minimum_required(VERSION 3.16)
project(hello NONE)
include(../ace-program.cmake)

# STACK_SIZE is here only to show the option: the default (8 KB) is plenty for this program; 16 KB is set to show the syntax.
ace_program(hello SOURCES hello.c STACK_SIZE 16384)

ace_lua_module(hellomod SOURCES hellomod.c)
