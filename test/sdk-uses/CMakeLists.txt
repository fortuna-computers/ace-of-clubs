# The Makefile's program with the SDK's CMake recipe (16.72).
cmake_minimum_required(VERSION 3.16)
project(uses NONE)
include(../../sdk/ace-program.cmake)

ace_program(uses SOURCES uses.c USES ui)
