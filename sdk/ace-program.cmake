# Ace of Clubs program SDK, CMake version. ace.mk is the same recipe for
# make: change both together (`make test` in kernel/ builds sdk/example with each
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
# ace_lua_module(<name> SOURCES <file>... [the same options but STACK_SIZE])
# builds the Lua C module <OUTPUT_DIR>/<name>.so (target ace_<name>.so):
# Lua's headers (sdk/lua/) on the include path, only luaopen_* exported. Its
# names may also be Lua's C API (lua_*, luaL_*), which the kernel's dlopen
# finds in the lua program. Copy it to /sd/lib/lua/ and `require "<name>"`.
#
# What a program is (see .claude/modules/kernel/loader.md): a position-independent
# shared object whose entry point is main, linked with no C library. The
# names it leaves undefined are resolved on the board by the loader from
# symbols.txt; the build fails if one is not there. The compiler is the one
# ESP-IDF installs (xtensa-esp32s3-elf-gcc, on PATH after ESP-IDF's export.sh).
include_guard(GLOBAL)
cmake_minimum_required(VERSION 3.16)
# An option given an empty value (STACK_SIZE "" from a variable that isn't
# set) counts as not given, without a warning. Functions keep the policies
# in effect where they are defined.
if(POLICY CMP0174)
    cmake_policy(SET CMP0174 NEW)
endif()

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
               -I "${ACE_SDK}/include" -I "${ACE_SDK}/fortuna_client" -I "${ACE_SDK}/wm" -I "${ACE_SDK}/service"
               -I "${ACE_SDK}/ui" -I "${ACE_SDK}/game" -I "${ACE_SDK}/vterm/include" -I "${ACE_SDK}/zlib/include" -I "${ACE_SDK}/md4c" -I "${ACE_SDK}/wav" -I "${ACE_SDK}/mp3" -I "${ACE_SDK}/mod" -I "${ACE_SDK}/xm" -I "${ACE_SDK}/xm/compat" -I "${ACE_SDK}/audiofile" -I "${ACE_SDK}/util" -I "${ACE_SDK}/http" -I "${ACE_SDK}/mail" -I "${ACE_SDK}/ftp" -I "${ACE_SDK}/gopher" -I "${ACE_SDK}/stb" -I "${ACE_SDK}/jpegdec" -I "${ACE_SDK}/spng" -I "${ACE_SDK}/image"
               -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1)   # what zlib's ./configure would set (<zconf.h>)
# The graphics card's client library (<fortuna_client.h>: fc_line()...,
# fc_parser_feed()): a program that draws adds it to its SOURCES;
# --gc-sections drops what it doesn't use.
set(ACE_FORTUNA_CLIENT "${ACE_SDK}/fortuna_client/fortuna_client.c")
# The window manager's client library (<wm_client.h>: wm_connect(),
# wm_draw()...), for GUI programs; it includes the card's client library.
set(ACE_WM_CLIENT "${ACE_SDK}/wm/wm_client.c" "${ACE_SDK}/wm/wm_proto.c" "${ACE_FORTUNA_CLIENT}")
# The service manager's client library (<service.h>: service_list(),
# service_start()...; task 3.14), for programs that control init's services.
set(ACE_SERVICE "${ACE_SDK}/service/service_client.c" "${ACE_SDK}/service/service_proto.c")
# The widget library (<ui.h>: ui_init(), ui_window_new(), ui_run()...), for
# GUI programs with widgets; it includes the WM's client library.
file(GLOB ACE_UI "${ACE_SDK}/ui/ui_*.c")
list(APPEND ACE_UI ${ACE_WM_CLIENT})
# The game library (<game.h>: game_open(), game_run(), game_rect()...; task
# 9.17), for games; it includes the WM's client library.
file(GLOB ACE_GAME "${ACE_SDK}/game/game_*.c")
list(APPEND ACE_GAME ${ACE_WM_CLIENT})
# The terminal emulator library (<vterm.h>: vterm_new(), vterm_input_write()...),
# libvterm unchanged: a program that parses escape sequences adds it to its SOURCES.
file(GLOB ACE_VTERM "${ACE_SDK}/vterm/src/*.c")
# zlib unchanged (<zlib.h>: deflate, inflate, gzopen/gzdopen/gzread/gzwrite on
# fds): a program that compresses adds it to its SOURCES; zlib's sources warn
# under -Wall -Wextra, so give the program -w.
file(GLOB ACE_ZLIB "${ACE_SDK}/zlib/src/*.c")
# libgit2 1.9.7 unchanged (<git2.h>; 14.24, doc/developer/libgit2.md), with our
# glue in libgit2/ace/ and zlib: a program that uses git adds ACE_LIBGIT2 to its
# SOURCES and ACE_LIBGIT2_CFLAGS to its CFLAGS. Its sources warn under
# -Wall -Wextra, so give the program -w as well.
set(ace_git "${ACE_SDK}/libgit2")
file(GLOB ACE_LIBGIT2 "${ace_git}/src/libgit2/*.c" "${ace_git}/src/libgit2/streams/*.c"
                      "${ace_git}/src/libgit2/transports/*.c" "${ace_git}/src/util/*.c"
                      "${ace_git}/src/util/unix/*.c" "${ace_git}/src/util/allocators/*.c"
                      "${ace_git}/src/util/hash/*.c" "${ace_git}/src/util/hash/sha1dc/*.c"
                      "${ace_git}/src/util/hash/rfc6234/*.c" "${ace_git}/deps/llhttp/*.c"
                      "${ace_git}/deps/pcre2/*.c" "${ace_git}/deps/xdiff/*.c" "${ace_git}/ace/*.c")
list(APPEND ACE_LIBGIT2 ${ACE_ZLIB})
# _GNU_SOURCE: newlib's qsort_r is the GNU one only with it. compat.h declares
# the shims (ace/compat.c) in every file, so upstream's stay unchanged.
# int32_t is long here, int elsewhere: libgit2 mixes the two pointers, which
# GCC 14+ rejects by default.
set(ACE_LIBGIT2_CFLAGS -D_GNU_SOURCE -include "${ace_git}/ace/compat.h" -Wno-incompatible-pointer-types
                       -I "${ace_git}/ace" -I "${ace_git}/include" -I "${ace_git}/src/util" -I "${ace_git}/src/libgit2"
                       -I "${ace_git}/deps/llhttp" -I "${ace_git}/deps/pcre2" -I "${ace_git}/deps/xdiff")
# The network helpers (<net_util.h>, 16.26a): connect with timeout, listen, accept.
set(ACE_UTIL_NET "${ACE_SDK}/util/net_util.c")
# Base64 (<b64.h>, 8.18a): ssh and the mail library.
set(ACE_UTIL_B64 "${ACE_SDK}/util/b64.c")
# The HTTP library (<url.h>, <http.h>): URLs and the HTTP/1.1 request builder and
# response parser, the blocking client (<http_client.h>) and the network helpers it uses.
# The Gopher library (gopher_url.h, gopher_menu.h, gopher_hist.h, gopher_net.h): URLs,
# menu and text parsing, history and the blocking fetch, and the network helpers it uses.
set(ACE_GOPHER "${ACE_SDK}/gopher/gopher_url.c" "${ACE_SDK}/gopher/gopher_menu.c" "${ACE_SDK}/gopher/gopher_hist.c" "${ACE_SDK}/gopher/gopher_net.c" ${ACE_UTIL_NET})
set(ACE_HTTP "${ACE_SDK}/http/url.c" "${ACE_SDK}/http/http.c" "${ACE_SDK}/http/http_client.c" "${ACE_SDK}/http/http_pool.c" "${ACE_SDK}/http/http_cookie.c" ${ACE_UTIL_NET} ${ACE_ZLIB})
# The FTP library (<ftp.h>, <ftp_url.h>, <ftp_reply.h>, <ftp_list.h>, 17.2a): the session, the
# parsers and the network helpers it uses.
file(GLOB ACE_FTP "${ACE_SDK}/ftp/ftp*.c")
list(APPEND ACE_FTP ${ACE_UTIL_NET})
# The mail library (<mime.h>, <imap_parse.h>, <imap.h>, 17.4a; 17.4b adds <smtp.h>, <compose.h>).
set(ACE_MAIL "${ACE_SDK}/mail/mime.c" "${ACE_SDK}/mail/imap_parse.c" "${ACE_SDK}/mail/mail_conn.c" "${ACE_SDK}/mail/imap.c" "${ACE_SDK}/mail/smtp.c" "${ACE_SDK}/mail/compose.c" ${ACE_UTIL_B64} ${ACE_UTIL_NET})
# <path_util.h> and <file_util.h> (16.26b).
set(ACE_UTIL_PATH "${ACE_SDK}/util/path_util.c")
set(ACE_UTIL_FILE "${ACE_SDK}/util/file_util.c")
set(ACE_UTIL_FMT "${ACE_SDK}/util/fmt_util.c")
# <bookmarks.h>: the bookmark list and its file (17.2e1).
set(ACE_UTIL_BM "${ACE_SDK}/util/bookmarks.c")
# <size_util.h> (14.25a).
set(ACE_UTIL_SIZE "${ACE_SDK}/util/size_util.c")
# <open_util.h>: which program opens a file, and open_file (17.2h1).
set(ACE_UTIL_OPEN "${ACE_SDK}/util/open_util.c")
# The WAV reader (<wav.h>, 11.10a): a program that reads WAV files adds it to its SOURCES.
set(ACE_WAV "${ACE_SDK}/wav/wav.c")
# The MP3 reader (<mp3.h>, 11.11b): the same, with minimp3; the decoder needs ~18 KB of stack.
set(ACE_MP3 "${ACE_SDK}/mp3/mp3.c")
# The image decoder (17.6a): stb_image (PNG, JPEG, GIF, BMP from memory; README.ace there).
set(ACE_STB "${ACE_SDK}/stb/stb_image.c")
# The scaled JPEG decoder (16.50a): JPEGDEC (<jpegdec.h>; README.ace there).
set(ACE_JPEGDEC "${ACE_SDK}/jpegdec/jpegdec.c")
# The PNG decoder that reads row by row (16.50a): libspng on our zlib (README.ace there).
set(ACE_SPNG "${ACE_SDK}/spng/spng_ace.c" ${ACE_ZLIB})
# The image library (<image.h>, 17.6b): any image file to an FVB picture in the card's 16 colors, with stb_image.
set(ACE_IMAGE "${ACE_SDK}/image/image.c" "${ACE_SDK}/image/image_scale.c" "${ACE_SDK}/image/image_quant.c" "${ACE_SDK}/image/image_fvb.c" "${ACE_SDK}/image/image_jpeg.c" "${ACE_SDK}/image/image_png.c" ${ACE_JPEGDEC} ${ACE_SPNG} ${ACE_STB})
# The MOD reader (<mod.h>, 11.12a): micromod is #included by mod.c, so this is one source.
set(ACE_MOD "${ACE_SDK}/mod/mod.c")
# The XM reader (<xmfile.h>, 16.39c): libxm in four sources (README.ace there).
set(ACE_XM "${ACE_SDK}/xm/xmfile.c" "${ACE_SDK}/xm/libxm_xm.c" "${ACE_SDK}/xm/libxm_load.c" "${ACE_SDK}/xm/libxm_play.c")
# One reader over both (<audiofile.h>, 11.11c).
set(ACE_AUDIOFILE "${ACE_SDK}/audiofile/audiofile.c" ${ACE_WAV} ${ACE_MP3} ${ACE_MOD} ${ACE_XM})
# The game library loads sounds through it (9.17h3).
list(APPEND ACE_GAME ${ACE_AUDIOFILE})
# The terminal widget (<ui_term.h>: ui_term_new(), ui_term_write()...): libvterm
# in a widget, with both libraries it needs.
file(GLOB ACE_UI_TERM "${ACE_SDK}/ui/term/*.c")
list(APPEND ACE_UI_TERM ${ACE_VTERM} ${ACE_UI})
# The code editor (<ui_code.h>, 9.2.19): its text model and widget, with the
# widget library. Opt-in like the terminal.
file(GLOB ACE_UI_CODE "${ACE_SDK}/ui/code/*.c")
list(APPEND ACE_UI_CODE "${ACE_SDK}/regex/ace_regex.c" ${ACE_UI})
# The Markdown view (9.2.18): the document model over md4c (unchanged, compiles
# warning-free), in a widget, with both libraries it needs.
file(GLOB ACE_UI_VIEW "${ACE_SDK}/ui/view/*.c")
list(APPEND ACE_UI_VIEW "${ACE_SDK}/md4c/md4c.c" ${ACE_IMAGE} ${ACE_UI})
# The Organize Bookmarks dialog (<ui_bookmarks.h>, 17.2e1): with the list and the widget library.
file(GLOB ACE_UI_BM "${ACE_SDK}/ui/bm/*.c")
list(APPEND ACE_UI_BM ${ACE_UTIL_BM} ${ACE_UI})
# -Bsymbolic: a program's calls to its own global functions are bound when
# it is linked, not looked up by name on the board (where the kernel's
# symbols would come first). -u: keep rodata_align.c's constant even when a
# version script hides it.
# (Programs add -e main.)
set(ACE_LDFLAGS -shared -nostdlib -nostartfiles -Wl,--gc-sections -Wl,-Bsymbolic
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

# The rule shared by ace_program, ace_lua_module and ace_library: compile,
# link, strip, check the names it uses (check_program.cmake; LUA_MODULE also
# allows Lua's API, and the shared libraries in LIBS their functions), and
# only then give the file its name.
function(ace_link name out ldflags lua_module)
    cmake_parse_arguments(PARSE_ARGV 4 arg "NO_TARGET" "OUTPUT_DIR"
                          "SOURCES;CFLAGS;LDFLAGS;LIBS;DEPENDS")
    set(shared_libs ${arg_LIBS})
    list(FILTER shared_libs INCLUDE REGEX "\\.so(\\.[0-9]+)?$")
    add_custom_command(OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${arg_OUTPUT_DIR}"
        COMMAND "${ACE_CC}" ${ACE_CFLAGS} ${arg_CFLAGS} ${ldflags} ${arg_LDFLAGS}
                -o "${out}.debug" ${arg_SOURCES} "${ACE_SDK}/rodata_align.c" ${arg_LIBS} "${ACE_LIBGCC}"
        # Also the Xtensa property tables (.xt.prop, .xt.lit): only the linker
        # and debuggers use them, and they were about a third of each file.
        COMMAND "${ace_cross_prefix}strip" --strip-unneeded -R .xt.prop -R .xt.lit
                -o "${out}.tmp" "${out}.debug"
        COMMAND ${CMAKE_COMMAND} -D "NM=${ace_cross_prefix}nm" -D "ELF=${out}.tmp" -D "NAME=${name}"
                -D "LUA_MODULE=${lua_module}" -D "LIBRARIES=${shared_libs}"
                -P "${ACE_SDK}/check_program.cmake"
        COMMAND ${CMAKE_COMMAND} -E rename "${out}.tmp" "${out}"   # only a checked file
        DEPENDS ${arg_SOURCES} ${arg_LIBS} ${arg_DEPENDS} "${ACE_SDK}/rodata_align.c" "${ACE_LIBGCC}"
                "${ACE_SDK}/symbols.txt" "${ACE_SDK}/symbols.cmake" "${ACE_SDK}/check_program.cmake"
        COMMENT "Building ${name}"
        VERBATIM)
    if(NOT arg_NO_TARGET)
        add_custom_target(ace_${name} ALL DEPENDS "${out}")
    endif()
endfunction()

# Check ace_program's and ace_lua_module's arguments; the SOURCES made
# absolute and OUTPUT_DIR defaulted, in the caller's arg_ variables.
macro(ace_parse_args function name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "NO_TARGET" "STACK_SIZE;OUTPUT_DIR"
                          "SOURCES;CFLAGS;LDFLAGS;LIBS;DEPENDS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${function}(${name}): unknown arguments ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_SOURCES)
        message(FATAL_ERROR "${function}(${name}): no SOURCES")
    endif()
    if(NOT arg_OUTPUT_DIR)
        set(arg_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
    list(TRANSFORM arg_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" REGEX "^[^/]")
    set(arg_no_target "")
    if(arg_NO_TARGET)
        set(arg_no_target NO_TARGET)
    endif()
endmacro()

function(ace_program name)
    ace_parse_args(ace_program ${name})
    set(ldflags ${ACE_LDFLAGS} -e main)
    if(arg_STACK_SIZE)
        # The size goes into the ELF file's PT_GNU_STACK header, where the
        # loader reads it. noexecstack: libgcc's objects have no
        # .note.GNU-stack, and ld warns.
        list(APPEND ldflags -Wl,-z,stack-size=${arg_STACK_SIZE} -Wl,-z,noexecstack)
    endif()
    ace_link(${name} "${arg_OUTPUT_DIR}/${name}" "${ldflags}" OFF ${arg_no_target}
             OUTPUT_DIR "${arg_OUTPUT_DIR}" SOURCES ${arg_SOURCES} CFLAGS ${arg_CFLAGS}
             LDFLAGS ${arg_LDFLAGS} LIBS ${arg_LIBS} DEPENDS ${arg_DEPENDS})
endfunction()

function(ace_lua_module name)
    ace_parse_args(ace_lua_module ${name})
    if(arg_STACK_SIZE)
        message(FATAL_ERROR "ace_lua_module(${name}): a module runs on its program's stack (no STACK_SIZE)")
    endif()
    file(GLOB lua_headers "${ACE_SDK}/lua/*.h")
    set(ldflags ${ACE_LDFLAGS} -Wl,--version-script=${ACE_SDK}/lua/lua-module.map)
    ace_link(${name}.so "${arg_OUTPUT_DIR}/${name}.so" "${ldflags}" ON ${arg_no_target}
             OUTPUT_DIR "${arg_OUTPUT_DIR}" SOURCES ${arg_SOURCES}
             CFLAGS -I "${ACE_SDK}/lua" ${arg_CFLAGS} LDFLAGS ${arg_LDFLAGS} LIBS ${arg_LIBS}
             DEPENDS ${arg_DEPENDS} ${lua_headers} "${ACE_SDK}/lua/lua-module.map")
endfunction()

# ace_library(<name> SOURCES <file>... [the same options but STACK_SIZE])
# builds the shared library <OUTPUT_DIR>/<name> (name with its version, e.g.
# libdltest.so.1; target ace_<name>): every global function is exported, its
# copy of libgcc is not. A program or another library that uses it lists the
# file in its LIBS: GNU ld then writes a DT_NEEDED entry with <name>, and the
# loader loads /sys/lib/<name> into the process at spawn
# (.claude/modules/kernel/loader.md "Shared libraries (16.58)").
function(ace_library name)
    ace_parse_args(ace_library ${name})
    if(arg_STACK_SIZE)
        message(FATAL_ERROR "ace_library(${name}): a library runs on its program's stack (no STACK_SIZE)")
    endif()
    set(ldflags ${ACE_LDFLAGS} -Wl,--exclude-libs,ALL -Wl,-soname,${name})
    ace_link(${name} "${arg_OUTPUT_DIR}/${name}" "${ldflags}" OFF ${arg_no_target}
             OUTPUT_DIR "${arg_OUTPUT_DIR}" SOURCES ${arg_SOURCES} CFLAGS ${arg_CFLAGS}
             LDFLAGS ${arg_LDFLAGS} LIBS ${arg_LIBS} DEPENDS ${arg_DEPENDS})
endfunction()
