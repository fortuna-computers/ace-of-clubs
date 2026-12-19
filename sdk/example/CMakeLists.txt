# Builds the sample program and Lua C module with the SDK's CMake recipe:
#   cmake -B build && cmake --build build      -> build/hello, build/hellomod.so,
#                                                 build/libhello.so.1, build/hellouse
# Then copy build/hello to the SD card and run it (/sd/hello), and
# build/hellomod.so to /sd/lib/lua/ (require "hellomod" in lua).
cmake_minimum_required(VERSION 3.16)
project(hello NONE)
include(../ace-program.cmake)

# STACK_SIZE is here only to show the option: the default (8 KB) is plenty for this program; 16 KB is set to show the syntax.
ace_program(hello SOURCES hello.c STACK_SIZE 16384)

ace_lua_module(hellomod SOURCES hellomod.c)

# A shared library and a program that uses it (doc/developer/shared-libraries.md).
ace_library(hello VERSION 1 SOURCES hellolib.c)
ace_program(hellouse SOURCES hellouse.c USES hello)
