# Reads symbols.txt, the list of symbols programs may use. Run as a script
# by main/rom.cmake to generate the loader's table:
#   cmake -D SYMBOLS=symbols.txt -D OUT_C=loader_symbols.c -P symbols.cmake
# and included by main/check_program.cmake to check a program's undefined
# symbols.
cmake_minimum_required(VERSION 3.16)   # policies, when run with cmake -P

# loader_read_symbols(FILE NAMES TARGETS): the symbol names in NAMES and, at
# the same index, the kernel symbol each one means in TARGETS (the name
# itself for a pass-through). A bad line stops the build, naming it.
function(loader_read_symbols file names_var targets_var)
    file(STRINGS "${file}" lines)
    set(names "")
    set(targets "")
    set(line_number 0)
    foreach(line IN LISTS lines)
        math(EXPR line_number "${line_number} + 1")
        string(REGEX REPLACE "#.*" "" line "${line}")
        string(STRIP "${line}" line)
        if(line STREQUAL "")
            continue()
        endif()
        string(REGEX REPLACE "[ \t]+" ";" words "${line}")
        list(LENGTH words word_count)
        list(GET words 0 name)
        set(target "${name}")
        if(word_count EQUAL 2)
            list(GET words 1 target)
        elseif(NOT word_count EQUAL 1)
            message(FATAL_ERROR "${file}:${line_number}: expected NAME or NAME TARGET, got \"${line}\"")
        endif()
        foreach(word IN ITEMS "${name}" "${target}")
            if(NOT word MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
                message(FATAL_ERROR "${file}:${line_number}: \"${word}\" is not a C name")
            endif()
        endforeach()
        if(name IN_LIST names)
            message(FATAL_ERROR "${file}:${line_number}: ${name} is listed twice")
        endif()
        list(APPEND names "${name}")
        list(APPEND targets "${target}")
    endforeach()
    set(${names_var} "${names}" PARENT_SCOPE)
    set(${targets_var} "${targets}" PARENT_SCOPE)
endfunction()

# loader_write_table(FILE OUT_C): generate the loader's table
# (loader_symbols[], see loader_symbols.h) from the list in FILE. Each kernel symbol is declared
# under a private C name with an asm label, so no declaration clashes with a
# C library header or a compiler built-in. A symbol the firmware lacks fails
# the link, naming it.
function(loader_write_table file out_c)
    loader_read_symbols("${file}" names targets)
    set(declarations "")
    set(rows "")
    set(index 0)
    foreach(name IN LISTS names)
        list(GET targets ${index} target)
        string(APPEND declarations "extern char symbol_${index} __asm__(\"${target}\");\n")
        string(APPEND rows "    { \"${name}\", &symbol_${index} },\n")
        math(EXPR index "${index} + 1")
    endforeach()
    # file(CONFIGURE) rewrites the file only when its text changes.
    file(CONFIGURE OUTPUT "${out_c}" @ONLY CONTENT
"// Generated from kernel/loader/symbols.txt by kernel/loader/symbols.cmake. Do not edit.
#include \"loader/loader_symbols.h\"

@declarations@
const loader_symbol_t loader_symbols[] = {
@rows@};

const size_t loader_symbol_count = sizeof loader_symbols / sizeof loader_symbols[0];
")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    loader_write_table("${SYMBOLS}" "${OUT_C}")
endif()
