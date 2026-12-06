# ROM disk (/rom), included by main/CMakeLists.txt.
#
# Every plain file in the src/rom/ folder is packed into the firmware as
# const data, and every subfolder src/rom/<name>/ is a program: its .c files are
# compiled into the ELF file <name>. Both kinds end up in fs_rom_files[]
# (kernel/fs/fs_rom_dir.h), in one generated C file. #embed (C23) pulls each
# file's bytes in, and the compiler's dependency output makes a changed file
# rebuild it (sizes come from sizeof, so they follow). Folders listed in rom_subdirs (tests) are directories of the disk, one level deep;
# their entries are named "tests/hello" in the table.
# CONFIGURE_DEPENDS re-runs this on added or removed files.
#
# Programs are built with the same cross-compiler as the firmware but with
# nothing from ESP-IDF: standard C headers (newlib), position-independent
# code, no C library linked in (only libgcc, the compiler's own helpers). The
# names they leave undefined are resolved on the board by the loader, from
# kernel/loader/symbols.txt; check_program.cmake fails the build when one is
# missing there.
#
# Programs link a copy of libgcc without its .eh_frame sections: unwind info
# is never used on the board, and GNU ld 2.45 (esp-15.2.0) crashes ("double
# free or corruption") on the PDIFF32 relocations in it when linking a shared
# object. The 64-bit division helpers that Lua needs (__divdi3...) carry it.
set(rom_dir "${CMAKE_CURRENT_LIST_DIR}/../rom")
set(rom_name_max 31)   # FS_ROM_NAME_MAX
set(symbols_txt "${CMAKE_CURRENT_LIST_DIR}/../kernel/loader/symbols.txt")
set(symbols_cmake "${CMAKE_CURRENT_LIST_DIR}/../kernel/loader/symbols.cmake")
set(program_dir "${CMAKE_CURRENT_BINARY_DIR}/programs")
set(program_rodata_c "${CMAKE_CURRENT_LIST_DIR}/../programs/rodata_align.c")   # works around an elf_loader bug
set(program_include "${CMAKE_CURRENT_LIST_DIR}/../programs/include")   # ace.h

set(program_cflags -std=gnu23 -Os -Wall -Wextra -Werror -I "${program_include}"
                   -mlongcalls -fPIC -ffunction-sections -fdata-sections)
# -Bsymbolic: a program's calls to its own global functions are bound when
# it is linked, not looked up by name on the board (where the kernel's
# symbols would come first).
set(program_ldflags -shared -nostdlib -nostartfiles -e main -Wl,--gc-sections -Wl,-Bsymbolic)
# Stack sizes, in bytes, of the programs that need more than the 8 KB every
# process gets (kernel/proc/proc.c). Linked in with -z stack-size, which
# writes the size into the ELF file's PT_GNU_STACK header for the loader.
set(program_stack_size_lua 65536)
set(program_stack_size_sh 12288)    # measured 5.3 KB peak (8-command pipeline)
set(program_stack_size_vi 32768)
# Extra compiler flags per program. neatvi (src/rom/vi/, upstream with a few
# marked patches) warns under -Wextra, as sbase does: warnings off.
set(program_cflags_vi -w)
# Lua: our settings (rom/lua/lua_ace.h) without touching upstream's files.
set(program_cflags_lua -include "${CMAKE_CURRENT_LIST_DIR}/../rom/lua/lua_ace.h")
# sbase tree walks recurse once per directory level. A path has at most 255
# bytes, so at most ~126 levels; sized for that (measured per level: ls -R
# 530 B, cp -r 1.2 KB, rm -r 240 B, plus ~4 KB base). In PSRAM.
set(program_stack_size_ls 81920)
set(program_stack_size_rm 40960)
set(program_stack_size_cp 163840)
set(program_stack_size_mv 163840)     # cp -a, then rm -r, across volumes
set(program_stack_size_du 40960)      # recurse(), as rm
set(program_stack_size_find 65536)    # its own walk: 176 B frame + opendir/stat per level

string(REGEX REPLACE "gcc$" "" cross_prefix "${CMAKE_C_COMPILER}")   # .../xtensa-esp32s3-elf-

execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-libgcc-file-name
                OUTPUT_VARIABLE libgcc OUTPUT_STRIP_TRAILING_WHITESPACE)
set(program_libgcc "${program_dir}/libgcc.a")
add_custom_command(OUTPUT "${program_libgcc}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${program_dir}"
    COMMAND "${cross_prefix}objcopy" -R .eh_frame "${libgcc}" "${program_libgcc}"
    DEPENDS "${libgcc}"
    COMMENT "Copying libgcc for programs, without .eh_frame"
    VERBATIM)

# Build src/rom/<name>/*.c into ${program_dir}/<name>; the path in out_var.
function(rom_program name out_var)
    file(GLOB sources CONFIGURE_DEPENDS "${rom_dir}/${name}/*.c")
    file(GLOB headers CONFIGURE_DEPENDS "${rom_dir}/${name}/*.h" "${program_include}/*.h")
    if(NOT sources)
        message(FATAL_ERROR "src/rom/${name}/: a program folder needs at least one .c file")
    endif()
    get_filename_component(base "${name}" NAME)
    set(out "${program_dir}/${base}")
    set(ldflags ${program_ldflags})
    if(DEFINED program_stack_size_${base})
        # noexecstack: libgcc's objects have no .note.GNU-stack, and ld warns.
        list(APPEND ldflags -Wl,-z,stack-size=${program_stack_size_${base}} -Wl,-z,noexecstack)
    endif()
    add_custom_command(OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${program_dir}"
        COMMAND "${CMAKE_C_COMPILER}" ${program_cflags} ${program_cflags_${base}} ${ldflags}
                -o "${out}.debug" ${sources} "${program_rodata_c}" "${program_libgcc}"
        COMMAND "${cross_prefix}strip" --strip-unneeded -o "${out}" "${out}.debug"
        COMMAND ${CMAKE_COMMAND} -D "NM=${cross_prefix}nm" -D "ELF=${out}" -D "NAME=${base}"
                -D "SYMBOLS=${symbols_txt}" -D "SYMBOLS_CMAKE=${symbols_cmake}"
                -P "${CMAKE_CURRENT_LIST_DIR}/check_program.cmake"
        DEPENDS ${sources} ${headers} "${program_rodata_c}" "${program_libgcc}" "${symbols_txt}" "${symbols_cmake}"
                "${CMAKE_CURRENT_LIST_DIR}/check_program.cmake"
        COMMENT "Building program src/rom/${name}"
        VERBATIM)
    set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

# sbase tools (src/sbase/, upstream unchanged; DECISIONS 2026-12-05): each name
# in sbase_tools becomes the ELF /rom/<name>, built from <name>.c, sbase's
# libutil and libutf, and the port's own files (src/sbase-port/: a header
# forced into every file and replacements for newlib functions, see
# doc/modules/apps/coreutils.md). Unused code is dropped by --gc-sections.
# Upstream warns under -Wextra, so the warnings are off for this code (sbase
# is C99 and runs fine as gnu11).
set(sbase_dir "${CMAKE_CURRENT_LIST_DIR}/../sbase")
set(sbase_port_dir "${CMAKE_CURRENT_LIST_DIR}/../sbase-port")
set(sbase_tools echo true false cat ls pwd mkdir rmdir rm cp mv touch head tail wc grep sed sort
                uniq cut tr tee od cmp basename dirname date sleep printf test env printenv which
                find xargs du seq strings)   # one name per ported tool (tasks 3.3.x)
set(sbase_cflags -std=gnu11 -Os -w -mlongcalls -fPIC -ffunction-sections -fdata-sections
                 -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=700 -D_FILE_OFFSET_BITS=64
                 -include "${sbase_port_dir}/ace_compat.h"
                 -I "${sbase_port_dir}/include" -I "${sbase_port_dir}/musl/include"
                 -I "${program_include}" -I "${sbase_dir}")

# libutil, libutf and the port's own code, compiled once into an archive that
# every tool links (a tool only gets the members it uses). The port's code
# includes musl's regular expressions (sbase-port/musl/README-ace), whose
# regex.h replaces newlib's for every sbase file (see -I above): its regex_t
# is musl's.
file(GLOB sbase_lib_sources CONFIGURE_DEPENDS "${sbase_dir}/libutil/*.c" "${sbase_dir}/libutf/*.c")
list(FILTER sbase_lib_sources EXCLUDE REGEX "/libutil/eprintf\\.c$")   # replaced in ace_compat.c
file(GLOB sbase_headers CONFIGURE_DEPENDS "${sbase_dir}/*.h" "${sbase_dir}/libutf/*.h" "${sbase_port_dir}/*.h")
set(sbase_lib "${program_dir}/libsbase.a")
set(sbase_obj_dir "${program_dir}/libsbase")
set(sbase_musl_sources "${sbase_port_dir}/musl/regcomp.c" "${sbase_port_dir}/musl/regexec.c"
                       "${sbase_port_dir}/musl/regerror.c" "${sbase_port_dir}/musl/tre-mem.c")
file(GLOB sbase_musl_headers CONFIGURE_DEPENDS "${sbase_port_dir}/musl/*.h" "${sbase_port_dir}/musl/include/*.h"
                                               "${sbase_port_dir}/musl/include/bits/*.h")
set(sbase_objs "")   # the .o files the compiler leaves in sbase_obj_dir
foreach(source IN LISTS sbase_lib_sources sbase_musl_sources ITEMS "${sbase_port_dir}/ace_compat.c")
    get_filename_component(base "${source}" NAME_WE)
    list(APPEND sbase_objs "${sbase_obj_dir}/${base}.o")
endforeach()
add_custom_command(OUTPUT "${sbase_lib}"
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${sbase_obj_dir}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${sbase_obj_dir}"
    COMMAND ${CMAKE_COMMAND} -E chdir "${sbase_obj_dir}" "${CMAKE_C_COMPILER}" ${sbase_cflags} -c ${sbase_lib_sources} "${sbase_port_dir}/ace_compat.c"
    COMMAND ${CMAKE_COMMAND} -E chdir "${sbase_obj_dir}" "${CMAKE_C_COMPILER}" ${sbase_cflags}
            -Dhidden= -DCHARCLASS_NAME_MAX=14 -I "${sbase_port_dir}/musl" -c ${sbase_musl_sources}
    COMMAND ${CMAKE_COMMAND} -E remove -f "${sbase_lib}"
    COMMAND "${cross_prefix}ar" rcs "${sbase_lib}" ${sbase_objs}
    DEPENDS ${sbase_lib_sources} "${sbase_port_dir}/ace_compat.c" ${sbase_headers}
            ${sbase_musl_sources} ${sbase_musl_headers}
    COMMENT "Building the sbase libraries (libutil, libutf, musl regex)"
    VERBATIM)

# Build sbase's <name>.c into ${program_dir}/<name>; the path in out_var.
function(rom_sbase_tool name out_var)
    set(out "${program_dir}/${name}")
    set(ldflags ${program_ldflags})
    if(DEFINED program_stack_size_${name})
        list(APPEND ldflags -Wl,-z,stack-size=${program_stack_size_${name}} -Wl,-z,noexecstack)
    endif()
    add_custom_command(OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${program_dir}"
        COMMAND "${CMAKE_C_COMPILER}" ${sbase_cflags} ${ldflags}
                -Wl,--version-script=${sbase_port_dir}/exports.map
                -Wl,-u,program_rodata_align
                -o "${out}.debug" "${sbase_dir}/${name}.c" "${program_rodata_c}"
                "${sbase_lib}" "${program_libgcc}"
        COMMAND "${cross_prefix}strip" --strip-unneeded -o "${out}" "${out}.debug"
        COMMAND ${CMAKE_COMMAND} -D "NM=${cross_prefix}nm" -D "ELF=${out}" -D "NAME=${name}"
                -D "SYMBOLS=${symbols_txt}" -D "SYMBOLS_CMAKE=${symbols_cmake}"
                -P "${CMAKE_CURRENT_LIST_DIR}/check_program.cmake"
        DEPENDS "${sbase_dir}/${name}.c" "${sbase_lib}" ${sbase_headers} "${sbase_port_dir}/exports.map"
                "${program_rodata_c}" "${program_libgcc}" "${symbols_txt}" "${symbols_cmake}"
                "${CMAKE_CURRENT_LIST_DIR}/check_program.cmake"
        COMMENT "Building sbase tool ${name}"
        VERBATIM)
    set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

# Folders of src/rom/ that are directories of /rom (their entries are files and
# program folders, as at the top). Only one level, and the list is fixed.
set(rom_subdirs tests)

set(rom_data "")
set(rom_table "")
set(rom_index 0)
set(programs "")
foreach(dir IN ITEMS "" ${rom_subdirs})
    if(dir STREQUAL "")
        set(dir_prefix "")
    else()
        set(dir_prefix "${dir}/")
    endif()
    file(GLOB rom_paths LIST_DIRECTORIES true CONFIGURE_DEPENDS "${rom_dir}/${dir_prefix}*")
    list(SORT rom_paths)
    foreach(path IN LISTS rom_paths)
        get_filename_component(name "${path}" NAME)
        if(dir STREQUAL "" AND name IN_LIST rom_subdirs)
            continue()
        endif()
        string(LENGTH "${name}" name_length)
        if(name_length GREATER rom_name_max)
            message(FATAL_ERROR "src/rom/${dir_prefix}${name}: name longer than ${rom_name_max} characters")
        endif()
        if(name MATCHES "[\"\\\\]")
            message(FATAL_ERROR "src/rom/${dir_prefix}${name}: quotes and backslashes are not allowed in names")
        endif()
        if(IS_DIRECTORY "${path}")
            rom_program("${dir_prefix}${name}" path)
            list(APPEND programs "${path}")
        endif()
        string(APPEND rom_data
               "static const uint8_t file_${rom_index}[] __attribute__((aligned(4))) = {\n"
               "#embed \"${path}\"\n"
               "};\n")
        string(APPEND rom_table "    { \"${dir_prefix}${name}\", file_${rom_index}, sizeof file_${rom_index} },\n")
        math(EXPR rom_index "${rom_index} + 1")
    endforeach()
endforeach()

foreach(name IN LISTS sbase_tools)
    if(NOT EXISTS "${sbase_dir}/${name}.c")
        message(FATAL_ERROR "sbase_tools: src/sbase/${name}.c does not exist")
    endif()
    if(EXISTS "${rom_dir}/${name}")
        message(FATAL_ERROR "sbase tool ${name}: src/rom/${name} has the same name in /rom")
    endif()
    string(LENGTH "${name}" name_length)
    if(name_length GREATER rom_name_max)
        message(FATAL_ERROR "sbase tool ${name}: name longer than ${rom_name_max} characters")
    endif()
    rom_sbase_tool("${name}" path)
    list(APPEND programs "${path}")
    string(APPEND rom_data
           "static const uint8_t file_${rom_index}[] __attribute__((aligned(4))) = {\n"
           "#embed \"${path}\"\n"
           "};\n")
    string(APPEND rom_table "    { \"${name}\", file_${rom_index}, sizeof file_${rom_index} },\n")
    if(name STREQUAL "test")
        set(sbase_test_index ${rom_index})
    endif()
    math(EXPR rom_index "${rom_index} + 1")
endforeach()
# /rom/[ is test under its other name, sharing its bytes (test.c checks
# argv[0] for "[" and then wants a closing "]").
if(DEFINED sbase_test_index)
    string(APPEND rom_table "    { \"[\", file_${sbase_test_index}, sizeof file_${sbase_test_index} },\n")
endif()

# file(CONFIGURE) rewrites the file only when its text changes.
set(rom_files_c "${CMAKE_CURRENT_BINARY_DIR}/fs_rom_files.c")
file(CONFIGURE OUTPUT "${rom_files_c}" @ONLY CONTENT
"// Generated by main/rom.cmake from the src/rom/ folder. Do not edit.
#include \"fs/fs_rom_dir.h\"

@rom_data@
const fs_rom_file_t fs_rom_files[] = {
@rom_table@};

const size_t fs_rom_file_count = sizeof fs_rom_files / sizeof fs_rom_files[0];
")
target_sources(${COMPONENT_LIB} PRIVATE "${rom_files_c}")
# The programs are built before the disk embeds them.
set_source_files_properties("${rom_files_c}" PROPERTIES OBJECT_DEPENDS "${programs}")

# The loader's symbol table, from the same list the programs are checked
# against; regenerated whenever the list changes.
set(symbols_c "${CMAKE_CURRENT_BINARY_DIR}/loader_symbols.c")
add_custom_command(OUTPUT "${symbols_c}"
    COMMAND ${CMAKE_COMMAND} -D "SYMBOLS=${symbols_txt}" -D "OUT_C=${symbols_c}" -P "${symbols_cmake}"
    DEPENDS "${symbols_txt}" "${symbols_cmake}"
    COMMENT "Generating the loader's symbol table"
    VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE "${symbols_c}")
