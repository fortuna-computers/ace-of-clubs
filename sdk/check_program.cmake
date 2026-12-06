# Run after a program is linked (ace-program.cmake, ace.mk): fails the build
# when the program uses a symbol the kernel does not export (symbols.txt, next
# to this file), instead of letting the loader refuse it on the board.
#
# cmake -D NM=... -D ELF=... -D NAME=... -P check_program.cmake
cmake_minimum_required(VERSION 3.16)   # policies, when run with cmake -P
include("${CMAKE_CURRENT_LIST_DIR}/symbols.cmake")
ace_read_symbols("${CMAKE_CURRENT_LIST_DIR}/symbols.txt" exported targets)

# -D: the dynamic symbol table. The ELF is stripped, so plain `nm -u` sees
# no symbols at all, prints a warning and succeeds: nothing was checked.
execute_process(COMMAND "${NM}" -D -u "${ELF}"
                OUTPUT_VARIABLE undefined
                RESULT_VARIABLE status)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "${NAME}: ${NM} -D -u ${ELF} failed")
endif()

string(REGEX MATCHALL "U [A-Za-z0-9_.$]+" uses "${undefined}")
set(missing "")
foreach(use IN LISTS uses)
    string(SUBSTRING "${use}" 2 -1 symbol)
    if(NOT symbol IN_LIST exported)
        list(APPEND missing "${symbol}")
    endif()
endforeach()
if(missing)
    list(JOIN missing ", " missing_text)
    message(FATAL_ERROR "${NAME} uses symbols the kernel does not export: ${missing_text} "
                        "(the list is the SDK's symbols.txt)")
endif()
