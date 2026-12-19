# Run after a program is linked (ace-program.cmake, ace.mk): fails the build
# when the program uses a symbol the kernel does not export (symbols.txt, next
# to this file), instead of letting the loader refuse it on the board.
#
# A Lua C module (-D LUA_MODULE=ON) may also use Lua's C API (lua_*, luaL_*, luaopen_*),
# which the lua program exports (programs/sh/lua/lua_exports.map). Lua's headers
# declare only real ones, and the compiler refuses undeclared calls.
#
# cmake -D NM=... -D ELF=... -D NAME=... [-D LUA_MODULE=ON] [-D LIBRARIES=<.so paths>] -P check_program.cmake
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

# A shared library the program links (-D LIBRARIES=<paths>, 16.58) provides
# the functions it defines.
foreach(library IN LISTS LIBRARIES)
    execute_process(COMMAND "${NM}" -D --defined-only "${library}"
                    OUTPUT_VARIABLE defined RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${NAME}: ${NM} -D --defined-only ${library} failed")
    endif()
    string(REGEX MATCHALL "[Tt] [A-Za-z0-9_.$]+" functions "${defined}")
    foreach(function IN LISTS functions)
        string(SUBSTRING "${function}" 2 -1 function)
        list(APPEND exported "${function}")
    endforeach()
endforeach()

string(REGEX MATCHALL "U [A-Za-z0-9_.$]+" uses "${undefined}")
set(missing "")
foreach(use IN LISTS uses)
    string(SUBSTRING "${use}" 2 -1 symbol)
    if(LUA_MODULE AND symbol MATCHES "^lua(L?_|open_)")
        continue()
    endif()
    if(NOT symbol IN_LIST exported)
        list(APPEND missing "${symbol}")
    endif()
endforeach()
if(missing)
    list(JOIN missing ", " missing_text)
    if(LUA_MODULE)
        set(exporters "the kernel and Lua do")
    else()
        set(exporters "the kernel does")
    endif()
    message(FATAL_ERROR "${NAME} uses symbols ${exporters} not export: ${missing_text} "
                        "(the kernel's list is the SDK's symbols.txt)")
endif()
