# Reads symbols.txt, the list of symbols programs may use (the ABI).
# Included by check_program.cmake (a program's undefined symbols must all be
# here) and by the firmware's loader table generator
# (src/kernel/loader/symbols.cmake).
include_guard(GLOBAL)

# ace_read_symbols(FILE NAMES TARGETS): the symbol names in NAMES and, at
# the same index, the kernel symbol each one means in TARGETS (the name
# itself for a pass-through). A bad line stops the build, naming it.
function(ace_read_symbols file names_var targets_var)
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
