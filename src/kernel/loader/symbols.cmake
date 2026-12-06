# Generates the loader's symbol table from the SDK's sdk/symbols.txt, the
# list of symbols programs may use. Run as a script by main/rom.cmake:
#   cmake -D SYMBOLS=symbols.txt -D OUT_C=loader_symbols.c -P symbols.cmake
cmake_minimum_required(VERSION 3.16)   # policies, when run with cmake -P
include("${CMAKE_CURRENT_LIST_DIR}/../../../sdk/symbols.cmake")   # ace_read_symbols

# loader_write_table(FILE OUT_C): generate the loader's table
# (loader_symbols[], see loader_symbols.h) from the list in FILE. Each kernel symbol is declared
# under a private C name with an asm label, so no declaration clashes with a
# C library header or a compiler built-in. A symbol the firmware lacks fails
# the link, naming it.
function(loader_write_table file out_c)
    ace_read_symbols("${file}" names targets)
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
"// Generated from sdk/symbols.txt by kernel/loader/symbols.cmake. Do not edit.
#include \"loader/loader_symbols.h\"

@declarations@
const loader_symbol_t loader_symbols[] = {
@rows@};

const size_t loader_symbol_count = sizeof loader_symbols / sizeof loader_symbols[0];
")
endfunction()

loader_write_table("${SYMBOLS}" "${OUT_C}")
