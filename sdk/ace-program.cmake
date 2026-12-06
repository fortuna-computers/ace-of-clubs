# Ace of Clubs program SDK, CMake version. ace.mk is the same recipe for
# make: change both together (`make test` in src/ builds sdk/example with each
# and fails if the two programs differ).
#
#   include(path/to/sdk/ace-program.cmake)
#   ace_program(hello SOURCES hello.c)
#
# ace_program(<name> SOURCES <file>...
#             [STACK_SIZE <bytes>]   stack the process gets (default 8 KB)
#             [CFLAGS <flag>...]     added after the SDK's, so they win
#             [LDFLAGS <flag>...]
#             [LIBS <file>...]       archives/objects to link, before libgcc
#             [DEPENDS <file>...]    rebuild when these change (headers...)
#             [OUTPUT_DIR <dir>]     default: the current binary dir
#             [NO_TARGET])           only the build rule, no target ace_<name>
# builds the ELF file <OUTPUT_DIR>/<name> (stripped; <name>.debug keeps the
# symbols) and, unless NO_TARGET, a target ace_<name> in ALL (not <name>:
# make, as CMake's generator, can't have a target named like a file). Copy the file to the
# SD card and run it by path.
#
# What a program is (see doc/modules/kernel/loader.md): a position-independent
# shared object whose entry point is main, linked with no C library. The
# names it leaves undefined are resolved on the board by the loader from
# symbols.txt; the build fails if one is not there. The compiler is the one
# ESP-IDF installs (xtensa-esp32s3-elf-gcc, on PATH after ESP-IDF's export.sh).
include_guard(GLOBAL)
cmake_minimum_required(VERSION 3.16)

set(ACE_SDK "${CMAKE_CURRENT_LIST_DIR}")

if(CMAKE_C_COMPILER MATCHES "xtensa-esp32s3-elf-gcc$")
    set(ACE_CC "${CMAKE_C_COMPILER}")   # inside the firmware build
else()
    find_program(ACE_CC xtensa-esp32s3-elf-gcc REQUIRED)
endif()
string(REGEX REPLACE "gcc$" "" ace_cross_prefix "${ACE_CC}")   # .../xtensa-esp32s3-elf-

# -mlongcalls: the program is loaded far from the kernel, beyond a direct
# call's reach. -fPIC: it runs wherever the loader puts it.
set(ACE_CFLAGS -std=gnu23 -Os -Wall -Wextra -mlongcalls -fPIC -ffunction-sections -fdata-sections
               -I "${ACE_SDK}/include")
# -Bsymbolic: a program's calls to its own global functions are bound when
# it is linked, not looked up by name on the board (where the kernel's
# symbols would come first). -u: keep rodata_align.c's constant even when a
# version script hides it.
set(ACE_LDFLAGS -shared -nostdlib -nostartfiles -e main -Wl,--gc-sections -Wl,-Bsymbolic
                -Wl,-u,program_rodata_align)

# Programs link a copy of libgcc (the compiler's own helpers, such as 64-bit
# division) without its .eh_frame sections: unwind info is never used on the
# board, and GNU ld 2.45 (esp-15.2.0) crashes ("double free or corruption")
# on the PDIFF32 relocations in it when linking a shared object.
execute_process(COMMAND "${ACE_CC}" -print-libgcc-file-name
                OUTPUT_VARIABLE ace_libgcc_original OUTPUT_STRIP_TRAILING_WHITESPACE)
set(ACE_LIBGCC "${CMAKE_BINARY_DIR}/ace-sdk/libgcc.a")
add_custom_command(OUTPUT "${ACE_LIBGCC}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/ace-sdk"
    COMMAND "${ace_cross_prefix}objcopy" -R .eh_frame "${ace_libgcc_original}" "${ACE_LIBGCC}"
    DEPENDS "${ace_libgcc_original}"
    COMMENT "Copying libgcc for programs, without .eh_frame"
    VERBATIM)

function(ace_program name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "NO_TARGET" "STACK_SIZE;OUTPUT_DIR"
                          "SOURCES;CFLAGS;LDFLAGS;LIBS;DEPENDS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ace_program(${name}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_SOURCES)
        message(FATAL_ERROR "ace_program(${name}): no SOURCES")
    endif()
    if(NOT arg_OUTPUT_DIR)
        set(arg_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
    list(TRANSFORM arg_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" REGEX "^[^/]")
    set(out "${arg_OUTPUT_DIR}/${name}")
    set(ldflags ${ACE_LDFLAGS})
    if(arg_STACK_SIZE)
        # The size goes into the ELF file's PT_GNU_STACK header, where the
        # loader reads it. noexecstack: libgcc's objects have no
        # .note.GNU-stack, and ld warns.
        list(APPEND ldflags -Wl,-z,stack-size=${arg_STACK_SIZE} -Wl,-z,noexecstack)
    endif()
    add_custom_command(OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${arg_OUTPUT_DIR}"
        COMMAND "${ACE_CC}" ${ACE_CFLAGS} ${arg_CFLAGS} ${ldflags} ${arg_LDFLAGS}
                -o "${out}.debug" ${arg_SOURCES} "${ACE_SDK}/rodata_align.c" ${arg_LIBS} "${ACE_LIBGCC}"
        COMMAND "${ace_cross_prefix}strip" --strip-unneeded -o "${out}.tmp" "${out}.debug"
        COMMAND ${CMAKE_COMMAND} -D "NM=${ace_cross_prefix}nm" -D "ELF=${out}.tmp" -D "NAME=${name}"
                -P "${ACE_SDK}/check_program.cmake"
        COMMAND ${CMAKE_COMMAND} -E rename "${out}.tmp" "${out}"   # only a checked program
        DEPENDS ${arg_SOURCES} ${arg_LIBS} ${arg_DEPENDS} "${ACE_SDK}/rodata_align.c" "${ACE_LIBGCC}"
                "${ACE_SDK}/symbols.txt" "${ACE_SDK}/symbols.cmake" "${ACE_SDK}/check_program.cmake"
        COMMENT "Building program ${name}"
        VERBATIM)
    if(NOT arg_NO_TARGET)
        add_custom_target(ace_${name} ALL DEPENDS "${out}")
    endif()
endfunction()
