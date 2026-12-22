# ROM disk (/sys), included by main/CMakeLists.txt.
#
# Every plain file in the programs/ folder is packed into the ROM image, and every subfolder programs/<name>/ is a program: its .c files are
# compiled into the ELF file <name>. A subfolder named <name>.so is a Lua C
# module instead (sdk's ace_lua_module), the file <name>.so. Both kinds end up in the
# manifest that mkrom.py packs into rom.bin (see the end of this file). Folders listed in rom_subdirs (demos) are directories of the disk, one level deep;
# their entries are named "demos/catch" in the table. The test programs
# (programs/tests/, 16.59) are built the same way but packed into tests.tgz, not
# listed on the disk (DECISIONS "Test programs as an archive (16.59)").
# CONFIGURE_DEPENDS re-runs this on added or removed files.
#
# Programs are built with the SDK's recipe (sdk/ace-program.cmake, see
# sdk/README.md), with the firmware's cross-compiler: standard C headers
# (newlib) and the SDK's own, nothing from ESP-IDF. The SDK's check fails the
# build when a program uses a symbol the kernel does not export
# (sdk/symbols.txt).
set(rom_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs")
set(rom_name_max 31)   # FS_ROM_NAME_MAX
set(ace_sdk_dir "${CMAKE_CURRENT_LIST_DIR}/../../sdk")
include("${ace_sdk_dir}/ace-program.cmake")
set(symbols_txt "${ACE_SDK}/symbols.txt")
set(symbols_cmake "${CMAKE_CURRENT_LIST_DIR}/../loader/symbols.cmake")
set(program_dir "${CMAKE_CURRENT_BINARY_DIR}/programs")
file(GLOB_RECURSE program_sdk_headers CONFIGURE_DEPENDS "${ACE_SDK}/include/*.h")

# Our own programs build without warnings.
set(program_cflags -Werror)
# Stack sizes, in bytes, of the programs that need more than the 8 KB every
# process gets (kernel/proc/proc.c).
set(program_stack_size_lua 65536)
set(program_stack_size_frotz 16384)   # View > Theme... runs a ui_view preview inside the input wait; measured peak 9.8 KB (18.9.3)
set(program_stack_size_sh 12288)    # measured 5.3 KB peak (8-command pipeline)
set(program_stack_size_vi 32768)
# posix_spawn loads the new program and its libraries on the caller's stack: from a UI callback that
# overflowed 8 KB (18.18.1: opening a file in the file manager reset the board).
set(program_stack_size_files 16384)
set(program_stack_size_ide 16384)       # runs programs and git from menu commands, as files
set(program_stack_size_settings 16384)  # previews a screensaver from its page, as files
set(program_stack_size_fetch 16384)   # URL buffers, the resolver, printf and getaddrinfo overflow 8 KB
set(program_stack_size_ftpwin 32768)  # provisional (17.2c1): measure, see ftp.md
set(program_stack_size_ftp 16384)     # library buffers, the resolver, printf and a listing line (peak: see ftp.md)
set(program_stack_size_gemfetch 16384) # TLS handshake on the caller's stack, as tlstest
set(program_sources_gemfetch ${ACE_GEMINI})
set(program_stack_size_tlstest 16384) # a TLS handshake runs on the caller's stack
set(program_stack_size_play 32768)   # minimp3 decoder scratch (11.11c)
set(program_stack_size_player 32768) # the decode runs in a ui_watch_fd callback on the main thread
set(program_stack_size_mdview 32768)  # the image decode runs in a UI_IMAGE callback (17.6d); doc/developer/image.md says 16 KB for the decode, to start: measure
set(program_stack_size_help 32768)    # as mdview
set(program_stack_size_imgview 32768) # the decode runs on the main thread (9.26): measure the peak
set(program_stack_size_gemini 32768)  # as gopherwin (17.19c1): measure
set(program_stack_size_wiki 32768)  # as gopherwin (17.15c): measure
set(program_stack_size_gopherwin 32768)  # 4 KB URL buffers in a few frames, the Markdown layout (17.1d): measure
set(program_stack_size_web 32768)       # as 14.3h: the TLS handshake and the layout run on the main thread (the job thread has its own); measure
set(program_stack_size_weather 32768)   # TLS runs on the fetcher's thread; the JSON parse and the list run on the main one (17.17b): measure the peak
set(program_stack_size_news 32768)      # TLS runs on the job thread; the JSON parse, the page and the list run on the main one (17.16b): measure the peak
set(program_stack_size_rss 32768)       # the layout and the HTML view of an item run on the main thread (17.14b): measure the peak
set(program_stack_size_mail 40960)  # the Options dialog, a UI callback per result, IMAP lines on the thread (17.4c1), a reply's texts (17.4c4): measure
set(program_stack_size_usenet 40960)   # as mail: the Options dialog, a UI callback per result, NNTP lines on the thread (17.20c): measure
set(program_stack_size_mp3smoke 32768) # minimp3 smoke test (11.11a): decoder scratch on the stack
set(program_stack_size_imgsmoke 16384) # stb_image smoke test (17.6a); to start: measure the peak
set(program_uses_imgsmoke image)
set(program_stack_size_xmsmoke 16384)  # libxm smoke test (16.39c); to start: measure the peak
set(program_sources_xmsmoke ${ACE_XM})
set(program_cflags_xmsmoke -O2)
# Extra compiler flags per program. neatvi (programs/sh/vi/, upstream with a few
# marked patches) warns under -Wextra, as sbase does: warnings off.
set(program_cflags_vi -w)
set(program_cflags_cpm -w -O2 -DCCP_INTERNAL)   # RunCPM (14.26b) warns under -Wall -Wextra, like vi
set(program_stack_size_cpm 16384)           # RunCPM keeps its 64 KB of RAM in bss; to start: measure the peak
# vtdump links libvterm (sdk/vterm/, upstream unchanged), which warns under
# -Wall -Wextra and the ROM's -Werror; the ACE recipes have no per-source
# flags, so warnings are off for the whole program (vtdump.c is also compiled
# with warnings on, by make test).
set(program_cflags_vtdump -w)
set(program_cflags_term -w)
# ssh links Monocypher (sdk/monocypher/, upstream unchanged; warnings off like zlib's).
# Its own files are compiled with -Wall -Wextra -Werror by make test's host build.
# The code the client and the server share is the private library programs/lib/ssh/ (14.12a).
set(SSH_LIB "${CMAKE_CURRENT_LIST_DIR}/../../programs/lib/ssh")
set(ACE_SSH_LIB ${SSH_LIB}/wire.c ${SSH_LIB}/cipher.c ${SSH_LIB}/kex.c ${SSH_LIB}/sha256.c
                ${SSH_LIB}/fingerprint.c ${SSH_LIB}/ssh_packet.c)
set(program_cflags_ssh -w -I "${CMAKE_CURRENT_LIST_DIR}/../../sdk/monocypher" -I "${SSH_LIB}")
set(program_sources_ssh "${CMAKE_CURRENT_LIST_DIR}/../../sdk/monocypher/monocypher.c"
                        "${CMAKE_CURRENT_LIST_DIR}/../../sdk/monocypher/monocypher-ed25519.c" ${ACE_SSH_LIB}
                        ${ACE_UTIL_NET} ${ACE_UTIL_B64})
set(program_stack_size_ssh 16384)   # peak 13.8 KB (a long interactive session, 2026-12-22)
# git is libgit2's lg2 front-end (programs/sh/git/) over libgit2 (sdk/libgit2/,
# upstream unchanged, with zlib), which warns under -Wall -Wextra (14.24b).
set(program_cflags_git -w ${ACE_LIBGIT2_CFLAGS})
set(program_sources_git ${ACE_LIBGIT2_ONLY})
set(program_uses_git z)
set(program_stack_size_git 32768)   # peaks: 9.9 KB offline (commit), 25.8 KB clone over HTTPS (14.24c).
# 48 KB broke `git add` (a new object's hex id came out garbled, 14.24d): keep 32 KB until that is understood.
# gzip and gunzip link zlib (sdk/zlib/, upstream unchanged), which warns under -Wall -Wextra.
set(program_cflags_gzip -w)
set(program_cflags_gunzip -w)
# Lua: our settings (programs/sh/lua/lua_ace.h) without touching upstream's files.
set(program_cflags_lua -include "${CMAKE_CURRENT_LIST_DIR}/../../programs/sh/lua/lua_ace.h")
# Extra sources per program, besides its folder's .c files. The programs
# that draw link the graphics card's client library.
set(program_sources_gputest "${ACE_FORTUNA_CLIENT}")
set(program_sources_gfxdemo "${ACE_FORTUNA_CLIENT}")
set(program_sources_gamesmoke "${ACE_FORTUNA_CLIENT}")
# The window manager and its clients link the WM's client library (which
# brings the card's).
# Library shared by the network servers (8.6b1).
set(REMOTE_LIB "${CMAKE_CURRENT_LIST_DIR}/../../programs/lib/remote")
set(program_cflags_telnetd -I "${REMOTE_LIB}")
set(program_sources_telnetd "${REMOTE_LIB}/remote.c" "${REMOTE_LIB}/remote_conf.c" ${ACE_UTIL_NET})
set(program_cflags_httpd -I "${REMOTE_LIB}")
set(program_sources_httpd "${REMOTE_LIB}/remote.c" "${REMOTE_LIB}/remote_conf.c" ${ACE_UTIL_NET})
# sshd (14.12c): the server engine of the shared SSH library, Monocypher, the remote lib.
set(program_cflags_sshd -w -I "${CMAKE_CURRENT_LIST_DIR}/../../sdk/monocypher" -I "${SSH_LIB}" -I "${REMOTE_LIB}"
                        -I "${CMAKE_CURRENT_LIST_DIR}/../../sdk/util")
set(program_sources_sshd "${CMAKE_CURRENT_LIST_DIR}/../../sdk/monocypher/monocypher.c"
                         "${CMAKE_CURRENT_LIST_DIR}/../../sdk/monocypher/monocypher-ed25519.c" ${ACE_SSH_LIB}
                         ${SSH_LIB}/sshd_proto.c ${SSH_LIB}/sshd_conn.c ${SSH_LIB}/hostkey_file.c
                         "${REMOTE_LIB}/remote.c" "${REMOTE_LIB}/remote_conf.c" ${ACE_UTIL_NET} ${ACE_UTIL_B64})
set(program_stack_size_sshd 16384)   # peak 6.9 KB (a shell, an exec and 100 KB through cat); the 16 KB leaves room
set(program_sources_gopher ${ACE_GOPHER})
set(program_sources_telnet ${ACE_UTIL_NET})
set(program_sources_nc ${ACE_UTIL_NET})
set(program_sources_fetch ${ACE_HTTP_ONLY})
set(program_uses_fetch z)
set(program_sources_ftp ${ACE_FTP})
set(program_sources_ftpwin ${ACE_UI_BM_ONLY} ${ACE_FTP} ${ACE_UTIL_FMT} ${ACE_UTIL_OPEN})
set(program_uses_ftpwin ui)
set(program_uses_play audio)
set(program_sources_wm ${ACE_UTIL_ART})
set(program_uses_wm wm)
set(program_sources_wmtest)
set(program_uses_wmtest wm)
set(program_sources_wmdemo)
set(program_uses_wmdemo wm)
set(program_sources_fontsmoke)
set(program_uses_fontsmoke wm)
set(program_sources_screenshot)
set(program_uses_screenshot wm)
# init answers the service manager's requests: its wire format is the client library's.
set(program_sources_init ${ACE_SERVICE} ${ACE_UTIL_SIZE})
set(program_sources_ramdisk ${ACE_UTIL_SIZE})
set(program_sources_service ${ACE_SERVICE})
# Programs with widgets link the widget library (which brings the WM's).
# uitest and uidemo show the Markdown view and the code editor: both bring
# the widget library, so drop the second copy.
set(program_sources_uitest)
set(program_uses_uitest uiview uicode)
list(REMOVE_DUPLICATES program_sources_uitest)
set(program_sources_uidemo ${program_sources_uitest})
set(program_uses_uidemo uiview uicode)
set(program_sources_wificonf)
set(program_uses_wificonf ui)
set(program_sources_settings ${ACE_SERVICE} ${ACE_UTIL_SIZE})
set(program_uses_settings ui)
set(program_sources_calc)
set(program_uses_calc ui)
# player reuses play's time and seek helpers (programs/sh/play/play_core.c).
set(PLAY_DIR "${CMAKE_CURRENT_LIST_DIR}/../../programs/sh/play")
set(program_cflags_player -I "${PLAY_DIR}")
set(program_sources_player "${PLAY_DIR}/play_core.c")
set(program_uses_player ui audio)
# dfrotz (14.28b): upstream's dumb front end (programs/sh/dfrotz/) on the vendored Frotz core
# (programs/lib/frotz/). The dumb files include "../common/frotz.h": the -I on blorb/ resolves it.
# Upstream's code is not ours: no warnings (-w), as for ide.
set(FROTZ_DIR "${CMAKE_CURRENT_LIST_DIR}/../../programs/lib/frotz")
file(GLOB FROTZ_CORE CONFIGURE_DEPENDS "${FROTZ_DIR}/common/*.c" "${FROTZ_DIR}/blorb/*.c")
file(GLOB FROTZ_HEADERS CONFIGURE_DEPENDS "${FROTZ_DIR}/common/*.h" "${FROTZ_DIR}/blorb/*.h")
set(program_sources_dfrotz ${FROTZ_CORE})
set(program_depends_dfrotz ${FROTZ_HEADERS})
set(program_cflags_dfrotz -I "${FROTZ_DIR}/blorb" -I "${FROTZ_DIR}/common" -w -std=gnu11 -include string.h -include stdlib.h)  # bool is a typedef there (not C23); missing.c needs string.h
# frotz (14.28d): the window program on the same core plus our OS layer (zos_*.c, zui.c,
# zscreen*.c in programs/wm/frotz/). The core's main is renamed (frotz.c has its own); the
# dumb front end's Blorb reader (dblorb.c) is shared. -w as for dfrotz: the core is upstream's.
set(program_sources_frotz ${FROTZ_CORE} "${CMAKE_CURRENT_LIST_DIR}/../../programs/sh/dfrotz/dblorb.c")
set(program_depends_frotz ${FROTZ_HEADERS})
set(program_cflags_frotz -I "${FROTZ_DIR}/blorb" -I "${FROTZ_DIR}/common" -w -std=gnu11 -include string.h -include stdlib.h -Dmain=frotz_core_main)
set(program_uses_frotz uiview)
set(program_sources_synth)
set(program_uses_synth ui)
set(program_sources_notepad)
set(program_uses_notepad uiview)
set(program_sources_hexedit)
set(program_uses_hexedit ui)
set(program_sources_i2cgui)
set(program_uses_i2cgui ui)
set(program_sources_files ${ACE_UTIL_PATH} ${ACE_UTIL_FMT} ${ACE_UTIL_OPEN})
set(program_uses_files ui)
set(program_sources_mdview ${ACE_UTIL_PATH} ${ACE_UTIL_FILE})
set(program_uses_mdview uiview)
set(program_sources_help ${ACE_UTIL_PATH} ${ACE_UTIL_FILE})
set(program_uses_help uiview)
set(program_sources_gopherwin ${ACE_UI_BM_ONLY} ${ACE_GOPHER})
set(program_uses_gopherwin uiview)
list(REMOVE_DUPLICATES program_sources_gopherwin)
set(program_sources_gemini ${ACE_UI_BM_ONLY} ${ACE_GEMINI})
set(program_uses_gemini uiview)
list(REMOVE_DUPLICATES program_sources_gemini)
set(program_sources_wiki ${ACE_HTTP_ONLY} ${ACE_CJSON})
set(program_uses_wiki uiview z image)
set(program_sources_weather ${ACE_HTTP_ONLY} ${ACE_CJSON})
set(program_uses_weather ui z)
set(program_sources_web ${ACE_UI_BM_ONLY} ${ACE_HTTP_ONLY})
list(REMOVE_DUPLICATES program_sources_web)
set(program_uses_web uiview z image)
# The picture queue and cache are the RSS reader's (17.16c): its two files, not a copy.
set(program_cflags_news -I "${CMAKE_CURRENT_LIST_DIR}/../../programs/wm/rss")
set(program_sources_news ${ACE_HTTP_ONLY} ${ACE_CJSON} "${CMAKE_CURRENT_LIST_DIR}/../../programs/wm/rss/rss_images.c")
set(program_uses_news uiview z image)
set(program_sources_rss ${ACE_UI_BM_ONLY} ${ACE_HTTP_ONLY} ${ACE_RSS} ${ACE_UTIL_FILE})
list(REMOVE_DUPLICATES program_sources_rss)
set(program_uses_rss uiview z)
set(program_sources_mail ${ACE_HTTP_ONLY} ${ACE_MAIL})
set(program_uses_mail uiview z image)
list(REMOVE_DUPLICATES program_sources_mail)
# The newsreader (17.20c) is the mail library's third client: host:port parsing (mail_conf.c)
# and the subject and quote of a reply (mail_reply.c) are mail's two files, not copies.
set(program_cflags_usenet -I "${CMAKE_CURRENT_LIST_DIR}/../../programs/wm/mail")
set(program_sources_usenet ${ACE_MAIL}
    "${CMAKE_CURRENT_LIST_DIR}/../../programs/wm/mail/mail_conf.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../programs/wm/mail/mail_reply.c")
set(program_uses_usenet uiview z)
list(REMOVE_DUPLICATES program_sources_usenet)
# The IDE: the code editor and the Markdown view (both bring the widget library, so drop the
# second copy), and the terminal widget for the output pane.
set(program_sources_ide ${ACE_UTIL_PATH})
set(program_uses_ide uicode uiview uiterm)
list(REMOVE_DUPLICATES program_sources_ide)
# libvterm (upstream unchanged) warns under -Wall -Wextra, so -w like term. The IDE's own
# sources are checked with -Wall -Wextra by hand (see the 9.5e4 commit).
set(program_cflags_ide -w)
# pixed reads and writes .fvb.gz: zlib (upstream unchanged, so -w like gzip).
set(program_sources_pixed ${ACE_UTIL_PATH})
set(program_uses_pixed ui z)
set(program_cflags_pixed -w)
# imgview gunzips .fvb.gz with zlib (as pixed) and links the image library.
set(program_sources_imgview ${ACE_UTIL_PATH} ${ACE_UTIL_FILE})
set(program_uses_imgview ui image)
set(program_cflags_imgview -w)
# The Lua binding of the widget library (programs/lualib/ui.so) links it too.
set(program_sources_ui.so)
set(program_uses_ui.so ui)
# So does the Lua binding of the game library (programs/lualib/game.so).
set(program_uses_game.so game)
# Games link the game library (which brings the WM's). programs/games/common/ is
# not a program: its files are compiled into each game (9.4e, DECISIONS "Games").
set(GAMES_COMMON "${CMAKE_CURRENT_LIST_DIR}/../../programs/games/common/pixmap.c"
                 "${CMAKE_CURRENT_LIST_DIR}/../../programs/games/common/scores.c"
                 "${CMAKE_CURRENT_LIST_DIR}/../../programs/games/common/sound.c")
set(program_sources_snake ${GAMES_COMMON})
set(program_uses_snake game)
file(GLOB games_common_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../../programs/games/common/*.h")
set(program_depends_snake ${games_common_headers})
set(program_sources_drop ${GAMES_COMMON})
set(program_uses_drop game)
set(program_depends_drop ${games_common_headers})
set(program_sources_lander ${GAMES_COMMON})
set(program_uses_lander game)
set(program_depends_lander ${games_common_headers})
set(program_sources_swarm ${GAMES_COMMON})
set(program_uses_swarm game)
set(program_depends_swarm ${games_common_headers})
set(program_sources_solitaire ${GAMES_COMMON})
set(program_uses_solitaire game)
set(program_depends_solitaire ${games_common_headers})
set(program_uses_starfield game)
# chip8 (14.27c): the core, screen diff and keys are in programs/wm/chip8/; pow() from libm.
set(program_uses_chip8 game)
set(program_uses_gamedemo game)
set(program_uses_gametest game)
# starbench (16.63a) draws the starfield's sky: the saver's model file, not a copy.
set(STARFIELD_DIR "${CMAKE_CURRENT_LIST_DIR}/../../programs/scrsavers/starfield")
set(program_cflags_starbench -I "${STARFIELD_DIR}")
set(program_sources_starbench "${STARFIELD_DIR}/starfield_sky.c")
set(program_uses_starbench game)
set(program_depends_starbench "${STARFIELD_DIR}/starfield_sky.h")
# The terminal emulator test links libvterm (sdk/vterm/, upstream unchanged).
set(program_sources_vtdump ${ACE_VTERM})
# gzip and gunzip link zlib.
set(program_uses_gzip z)
set(program_uses_gunzip z)
# gunzip.c includes gzip's source: rebuild it when that changes.
set(program_depends_gunzip "${CMAKE_CURRENT_LIST_DIR}/../../programs/sh/gzip/gzip.c")
# The terminal links the terminal widget (libvterm, and the widget library).
set(program_sources_term)
set(program_uses_term uiterm uiview)
# Extra linker flags per program. Lua exports its C API for C modules.
set(program_ldflags_lua -Wl,--version-script=${CMAKE_CURRENT_LIST_DIR}/../../programs/sh/lua/lua_exports.map)
set(program_depends_lua "${CMAKE_CURRENT_LIST_DIR}/../../programs/sh/lua/lua_exports.map")
# sbase tree walks recurse once per directory level. A path has at most 255
# bytes, so at most ~126 levels; sized for that (measured per level: ls -R
# 530 B, cp -r 1.2 KB, rm -r 240 B, plus ~4 KB base). In PSRAM.
set(program_stack_size_ls 81920)
set(program_stack_size_rm 40960)
set(program_stack_size_cp 163840)
set(program_stack_size_mv 163840)     # cp -a, then rm -r, across volumes
set(program_stack_size_du 40960)      # recurse(), as rm
set(program_stack_size_find 65536)    # its own walk: 176 B frame + opendir/stat per level
set(program_stack_size_gopher 32768)  # URL buffers of 4 KB in a few frames
set(program_stack_size_wm 16384)      # 5.6 KB peak measured (proc log) with the menu bar;
                                      # its card writes run the SPI driver on this stack

# Build programs/<name>/*.c into ${program_dir}/<name>; the path in out_var.
# A <name> ending in .so is a Lua C module.
function(rom_program name out_var)
    file(GLOB sources CONFIGURE_DEPENDS "${rom_dir}/${name}/*.c")
    file(GLOB headers CONFIGURE_DEPENDS "${rom_dir}/${name}/*.h")
    if(NOT sources)
        message(FATAL_ERROR "programs/${name}/: a program folder needs at least one .c file")
    endif()
    get_filename_component(base "${name}" NAME)
    if(base MATCHES "^(.+)\\.so$")
        ace_lua_module(${CMAKE_MATCH_1} NO_TARGET OUTPUT_DIR "${program_dir}"
                       SOURCES ${sources} ${program_sources_${base}} USES ${program_uses_${base}}
                       CFLAGS ${program_cflags} DEPENDS ${headers} ${program_sdk_headers})
        set(${out_var} "${program_dir}/${base}" PARENT_SCOPE)
        return()
    endif()
    ace_program(${base} NO_TARGET OUTPUT_DIR "${program_dir}" SOURCES ${sources} ${program_sources_${base}}
                STACK_SIZE ${program_stack_size_${base}}
                CFLAGS ${program_cflags} ${program_cflags_${base}}
                LDFLAGS ${program_ldflags_${base}} USES ${program_uses_${base}}
                DEPENDS ${headers} ${program_sdk_headers} ${program_depends_${base}}
                        "${ACE_SDK}/fortuna_client/fortuna_client.h"
                        "${ACE_SDK}/wm/wm_proto.h" "${ACE_SDK}/wm/wm_client.h"
                        "${ACE_SDK}/service/service.h" "${ACE_SDK}/service/service_proto.h"
                        "${ACE_SDK}/ui/ui.h" "${ACE_SDK}/ui/ui_internal.h" "${ACE_SDK}/ui/ui_backend.h"
                        "${ACE_SDK}/vterm/include/vterm.h" "${ACE_SDK}/vterm/include/vterm_keycodes.h")
    set(${out_var} "${program_dir}/${base}" PARENT_SCOPE)
endfunction()

# sbase tools (programs/sbase/, upstream unchanged; DECISIONS 2026-12-05): each name
# in sbase_tools becomes the ELF /sys/sh/sh/<name>, built from <name>.c, sbase's
# libutil and libutf, and the port's own files (programs/sbase-port/: a header
# forced into every file and replacements for newlib functions, see
# .claude/modules/apps/coreutils.md). Unused code is dropped by --gc-sections.
# Upstream warns under -Wextra, so the warnings are off for this code (sbase
# is C99 and runs fine as gnu11).
set(sbase_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/sbase")
set(sbase_port_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/sbase-port")
set(sbase_tools echo true false cat ls pwd mkdir rmdir rm cp mv touch head tail wc grep sed sort
                uniq cut tr tee od cmp basename dirname date sleep printf test env printenv which
                find xargs du seq strings tar chmod kill uname)   # one name per ported tool (tasks 3.3.x)
# sbase_cflags come after the SDK's (ACE_CFLAGS): the later -std wins, and -w
# silences every warning.
set(sbase_cflags -std=gnu11 -w
                 -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=700 -D_FILE_OFFSET_BITS=64
                 -include "${sbase_port_dir}/ace_compat.h"
                 -I "${sbase_port_dir}/include" -I "${sbase_port_dir}/musl/include"
                 -I "${sbase_dir}")

# libutil, libutf and the port's own code, compiled once into an archive that
# every tool links (a tool only gets the members it uses). The port's code
# includes musl's regular expressions (programs/sbase-port/musl/README-ace), whose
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
    COMMAND ${CMAKE_COMMAND} -E chdir "${sbase_obj_dir}" "${ACE_CC}" ${ACE_CFLAGS} ${sbase_cflags} -c ${sbase_lib_sources} "${sbase_port_dir}/ace_compat.c"
    COMMAND ${CMAKE_COMMAND} -E chdir "${sbase_obj_dir}" "${ACE_CC}" ${ACE_CFLAGS} ${sbase_cflags}
            -Dhidden= -DCHARCLASS_NAME_MAX=14 -I "${sbase_port_dir}/musl" -c ${sbase_musl_sources}
    COMMAND ${CMAKE_COMMAND} -E remove -f "${sbase_lib}"
    COMMAND "${ace_cross_prefix}ar" rcs "${sbase_lib}" ${sbase_objs}
    DEPENDS ${sbase_lib_sources} "${sbase_port_dir}/ace_compat.c" ${sbase_headers}
            ${sbase_musl_sources} ${sbase_musl_headers}
    COMMENT "Building the sbase libraries (libutil, libutf, musl regex)"
    VERBATIM)

# Build sbase's <name>.c into ${program_dir}/<name>; the path in out_var.
# exports.map makes only main visible (.claude/modules/apps/coreutils.md).
function(rom_sbase_tool name out_var)
    ace_program(${name} NO_TARGET OUTPUT_DIR "${program_dir}" SOURCES "${sbase_dir}/${name}.c"
                STACK_SIZE ${program_stack_size_${name}}
                CFLAGS ${sbase_cflags}
                LDFLAGS -Wl,--version-script=${sbase_port_dir}/exports.map
                LIBS "${sbase_lib}"
                DEPENDS ${sbase_headers} ${program_sdk_headers} "${sbase_port_dir}/exports.map")
    set(${out_var} "${program_dir}/${name}" PARENT_SCOPE)
endfunction()

# Folders of programs/ that are directories of /sys (their entries are files and
# program folders, as at the top). Only one level, and the list is fixed.
# sh: the text programs (programs/sh/<prog>/, plus the sbase tools); wm: the
# programs that open a window. Both are on the PATH (DECISIONS "ROM disk layout (1.7)").
# lualib: built-in Lua modules (Lua's package.path and cpath, rom/lua/lua_ace.h).
# etc: the built-in settings (kernel/config.h); etc/themes: the Settings app's themes; etc/textthemes: the text themes (ui_theme.h).
# demos/catch; tests/gamequit, gameerr: Lua game folders (not programs) for the runner;
# catchtl, gamequittl, gameerrtl: the same in Teal (5.4j).
# Shared libraries (16.58): /sys/lib/lib<name>.so.<n>, each built by
# ace_library; a program that uses one names it in program_uses_<program>
# (short names, as USES), the SDK's own ones once 16.58c/d list them.
set(lib_dir "${program_dir}/lib")
set(rom_libs "")   # the files that go into /sys/lib
function(rom_library name version folder)
    cmake_parse_arguments(PARSE_ARGV 3 arg "NOT_IN_ROM" "" "NEEDS")
    file(GLOB sources CONFIGURE_DEPENDS "${rom_dir}/${folder}/*.c")
    ace_library(${name} VERSION ${version} NO_TARGET OUTPUT_DIR "${lib_dir}" SOURCES ${sources}
                CFLAGS ${program_cflags} NEEDS ${arg_NEEDS})
    if(NOT arg_NOT_IN_ROM)
        set(rom_libs ${rom_libs} lib${name}.so.${version} PARENT_SCOPE)
    endif()
endfunction()
# The SDK's libraries (ACE_SDK_LIBRARIES): wm and ui (16.58c), the rest
# (16.58d), audio and game (16.58e). zlib, libvterm and the image decoders warn: -w.
set(lib_cflags_z -w)
set(lib_cflags_image -w)
set(lib_cflags_uiterm -w)
set(lib_cflags_audio -w -O2)   # minimp3, libxm, micromod (16.58e)
foreach(lib IN ITEMS wm ui z image uiview uicode uiterm audio game)
    ace_sdk_library(${lib} NO_TARGET OUTPUT_DIR "${lib_dir}" CFLAGS ${program_cflags} ${lib_cflags_${lib}})
    get_property(lib_file GLOBAL PROPERTY ACE_LIB_FILE_${lib})
    get_filename_component(lib_file "${lib_file}" NAME)
    list(APPEND rom_libs ${lib_file})
endforeach()
# The loader's tests (16.58a, dltest): a library, one that needs it, one left
# out of the ROM, and modules needing each (plain shared objects: ace_link).
rom_library(dltest 1 tests/libdltest)
rom_library(dltest2 1 tests/libdltest2 NEEDS dltest)
rom_library(dlmissing 1 tests/libdlmissing NOT_IN_ROM)
foreach(module IN ITEMS dlmod:dltest dlmodmissing:dlmissing)
    string(REPLACE ":" ";" module "${module}")
    list(GET module 0 module_name)
    list(GET module 1 module_needs)
    ace_library_files(module_libs ${module_needs})
    ace_link(${module_name}.so "${program_dir}/tests/${module_name}.so" "${ACE_LDFLAGS}" OFF NO_TARGET
             OUTPUT_DIR "${program_dir}/tests" SOURCES "${rom_dir}/tests/${module_name}/${module_name}.c"
             CFLAGS ${program_cflags} LIBS ${module_libs})
endforeach()
set(program_uses_dltest dltest dltest2)
set(program_uses_dlmissing dlmissing)

set(rom_subdirs sh wm games chip8 chip8/tests zcode scrsavers demos demos/html demos/catch demos/catchtl tests tests/gamequit tests/gameerr tests/gamequittl tests/gameerrtl lualib fonts etc etc/themes etc/textthemes etc/httpd etc/gopher etc/ftp etc/gemini etc/web etc/rss)
# Folders of programs/ that are not on the disk themselves: sbase's sources and
# its port, built by the sbase rules above, and LuaSocket's and LuaSec's subset, by the rules below.
set(rom_skip tests/libdltest tests/libdltest2 tests/libdlmissing tests/dlmod tests/dlmodmissing sbase sbase-port luasocket luasocket-port luassl teal teal-port lualib-decl lib games/common)   # lib: sources shared by programs (8.6b1)

# sh and wm share one PATH, so a name in both would be ambiguous (and the two
# programs would overwrite each other's output in program_dir).
file(GLOB sh_names RELATIVE "${rom_dir}/sh" CONFIGURE_DEPENDS "${rom_dir}/sh/*")
foreach(name IN LISTS sh_names)
    if(EXISTS "${rom_dir}/wm/${name}")
        message(FATAL_ERROR "programs/sh/${name} and programs/wm/${name}: the same name on the PATH")
    endif()
endforeach()

# One line of the manifest per file: name<TAB>source path (kernel/tools/mkrom.py).
set(rom_manifest_text "")
set(rom_inputs "")
# The test programs' entries (names "tests/...") go to their own manifest, packed by
# mktests.py into tests.tgz; tests/zipped.txt is a fixture of the ROM driver and stays.
set(tests_manifest_text "")
set(tests_inputs "")
# rom_add(name path [COMPRESS]): COMPRESS stores the file deflated (mkrom.py
# keeps it plain if that saves under 10%); the driver inflates it on open.
macro(rom_add rom_name rom_path)
    if("${ARGN}" STREQUAL "COMPRESS")
        string(APPEND rom_manifest_text "${rom_name}\t${rom_path}\tz\n")
    elseif("${ARGN}" STREQUAL "")
        string(APPEND rom_manifest_text "${rom_name}\t${rom_path}\n")
    else()
        message(FATAL_ERROR "rom_add(${rom_name}): unknown argument ${ARGN}")
    endif()
    list(APPEND rom_inputs "${rom_path}")
endmacro()
# rom_add_entry: rom_add, or the tests archive's list for a test program's entry.
macro(rom_add_entry entry_name entry_path)
    if("${entry_name}" MATCHES "^tests/" AND NOT "${entry_name}" STREQUAL "tests/zipped.txt")
        string(APPEND tests_manifest_text "${entry_name}\t${entry_path}\n")
        list(APPEND tests_inputs "${entry_path}")
    else()
        rom_add("${entry_name}" "${entry_path}" ${ARGN})
    endif()
endmacro()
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
        if("${dir_prefix}${name}" IN_LIST rom_subdirs OR "${dir_prefix}${name}" IN_LIST rom_skip)
            continue()
        endif()
        string(LENGTH "${name}" name_length)
        if(name_length GREATER rom_name_max)
            message(FATAL_ERROR "programs/${dir_prefix}${name}: name longer than ${rom_name_max} characters")
        endif()
        if(name MATCHES "[\"\\\\]")
            message(FATAL_ERROR "programs/${dir_prefix}${name}: quotes and backslashes are not allowed in names")
        endif()
        if(IS_DIRECTORY "${path}")
            rom_program("${dir_prefix}${name}" path)
            list(APPEND programs "${path}")
        endif()
        # The board fixture for compressed files (fs.t); it is the only one.
        if("${dir_prefix}${name}" STREQUAL "tests/zipped.txt")
            rom_add("${dir_prefix}${name}" "${path}" COMPRESS)
        else()
            rom_add_entry("${dir_prefix}${name}" "${path}")
        endif()
    endforeach()
endforeach()

foreach(name IN LISTS rom_libs)
    rom_add("lib/${name}" "${lib_dir}/${name}")
    list(APPEND programs "${lib_dir}/${name}")
endforeach()
# cpm's ROM drives A: to D: (14.26c, 18.8.1): programs/sh/cpm/disk/<X>/** as /sys/cpm/<X>/**,
# deflated. SOURCES.md is outside the drive folders and stays in the repository only.
get_filename_component(cpm_disk_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/sh/cpm/disk" ABSOLUTE)
file(GLOB_RECURSE cpm_disk_paths CONFIGURE_DEPENDS "${cpm_disk_dir}/[A-D]/*")
list(SORT cpm_disk_paths)
foreach(path IN LISTS cpm_disk_paths)
    file(RELATIVE_PATH relative "${cpm_disk_dir}" "${path}")
    get_filename_component(name "${relative}" NAME)
    string(LENGTH "${name}" name_length)
    if(name_length GREATER rom_name_max)
        message(FATAL_ERROR "cpm/${relative}: name longer than ${rom_name_max} characters")
    endif()
    rom_add("cpm/${relative}" "${path}" COMPRESS)
endforeach()
foreach(name IN ITEMS dlmod.so dlmodmissing.so)
    rom_add_entry("tests/${name}" "${program_dir}/tests/${name}")
    list(APPEND programs "${program_dir}/tests/${name}")
endforeach()

# The user documentation (doc/, DECISIONS "Documentation on the device (9.12a)"):
# every .md page as /sys/doc/<same path>, so the links between pages keep working
# and Help reads /sys/doc/README.md. The .png pictures go too (Help shows them,
# 17.6d); .fvb files do not. The folders are not in rom_subdirs: that list is fixed.
get_filename_component(doc_dir "${CMAKE_CURRENT_LIST_DIR}/../../doc" ABSOLUTE)
file(GLOB_RECURSE doc_paths CONFIGURE_DEPENDS "${doc_dir}/*.md" "${doc_dir}/*.png")
list(SORT doc_paths)
foreach(path IN LISTS doc_paths)
    file(RELATIVE_PATH relative "${doc_dir}" "${path}")
    get_filename_component(name "${relative}" NAME)
    string(LENGTH "${name}" name_length)
    if(name_length GREATER rom_name_max)
        message(FATAL_ERROR "doc/${relative}: name longer than ${rom_name_max} characters")
    endif()
    if(relative MATCHES "[\"\\\\]")
        message(FATAL_ERROR "doc/${relative}: quotes and backslashes are not allowed in names")
    endif()
    if(relative MATCHES "\\.md$")
        rom_add("doc/${relative}" "${path}" COMPRESS)   # 16.61: ~60% smaller, inflated on open
    else()
        rom_add("doc/${relative}" "${path}")   # .png is already deflated
    endif()
endforeach()

foreach(name IN LISTS sbase_tools)
    if(NOT EXISTS "${sbase_dir}/${name}.c")
        message(FATAL_ERROR "sbase_tools: programs/sbase/${name}.c does not exist")
    endif()
    if(EXISTS "${rom_dir}/sh/${name}" OR EXISTS "${rom_dir}/wm/${name}")
        message(FATAL_ERROR "sbase tool ${name}: programs/sh/${name} or programs/wm/${name} has the same name in /sys")
    endif()
    string(LENGTH "${name}" name_length)
    if(name_length GREATER rom_name_max)
        message(FATAL_ERROR "sbase tool ${name}: name longer than ${rom_name_max} characters")
    endif()
    rom_sbase_tool("${name}" path)
    list(APPEND programs "${path}")
    rom_add("sh/${name}" "${path}")
    if(name STREQUAL "test")
        set(sbase_test_path "${path}")
    endif()
endforeach()
# LuaSocket (programs/luasocket/, upstream's src/ unchanged; DECISIONS 2026-12-06,
# task 8.13): two Lua C modules and its Lua files, in LuaSocket's standard layout
# under /sys/lualib (socket/core.so, mime/core.so, socket.lua, socket/http.lua...).
# The port's own files (programs/luasocket-port/) are a header forced into every
# file and what the SDK lacks. Upstream's code builds with warnings off, as sbase.
set(luasocket_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/luasocket")
set(luasocket_port_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/luasocket-port")
set(luasocket_cflags -w -DLUASOCKET_NODEBUG -DSOCKET_POLL
                     -include "${luasocket_port_dir}/ace_luasocket.h"
                     -I "${luasocket_port_dir}/include")
file(GLOB luasocket_headers CONFIGURE_DEPENDS "${luasocket_dir}/*.h" "${luasocket_port_dir}/*.h")
set(luasocket_socket_sources luasocket timeout buffer io auxiliar compat options inet usocket
                             except select tcp udp)
list(TRANSFORM luasocket_socket_sources PREPEND "${luasocket_dir}/")
list(TRANSFORM luasocket_socket_sources APPEND ".c")
list(APPEND luasocket_socket_sources "${luasocket_port_dir}/ace_luasocket.c")
ace_lua_module(core NO_TARGET OUTPUT_DIR "${program_dir}/luasocket/socket"
               SOURCES ${luasocket_socket_sources}
               CFLAGS ${luasocket_cflags} DEPENDS ${luasocket_headers} ${program_sdk_headers})
ace_lua_module(core NO_TARGET OUTPUT_DIR "${program_dir}/luasocket/mime"
               SOURCES "${luasocket_dir}/mime.c" "${luasocket_dir}/compat.c"
               CFLAGS ${luasocket_cflags} DEPENDS ${luasocket_headers} ${program_sdk_headers})
# Lua `ssl` (programs/luassl/, task 8.17): LuaSec's layout (ssl.lua, ssl/core.so, ssl/https.lua).
set(luassl_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/luassl")
ace_lua_module(core NO_TARGET OUTPUT_DIR "${program_dir}/luassl/ssl"
               SOURCES "${luassl_dir}/ssl_core.c" DEPENDS ${program_sdk_headers})
# ROM name, then the file.
set(luasocket_files
    lualib/ssl/core.so    "${program_dir}/luassl/ssl/core.so"
    lualib/ssl.lua        "${luassl_dir}/ssl.lua"
    lualib/ssl/https.lua  "${luassl_dir}/https.lua"
    lualib/socket/core.so "${program_dir}/luasocket/socket/core.so"
    lualib/mime/core.so   "${program_dir}/luasocket/mime/core.so"
    lualib/socket.lua       "${luasocket_dir}/socket.lua"
    lualib/ltn12.lua        "${luasocket_dir}/ltn12.lua"
    lualib/mime.lua         "${luasocket_dir}/mime.lua"
    lualib/mbox.lua         "${luasocket_dir}/mbox.lua"
    lualib/socket/http.lua    "${luasocket_dir}/http.lua"
    lualib/socket/url.lua     "${luasocket_dir}/url.lua"
    lualib/socket/headers.lua "${luasocket_dir}/headers.lua"
    lualib/socket/tp.lua      "${luasocket_dir}/tp.lua"
    lualib/socket/ftp.lua     "${luasocket_dir}/ftp.lua"
    lualib/socket/smtp.lua    "${luasocket_dir}/smtp.lua")
list(APPEND programs "${program_dir}/luasocket/socket/core.so" "${program_dir}/luasocket/mime/core.so"
                     "${program_dir}/luassl/ssl/core.so")
while(luasocket_files)
    list(POP_FRONT luasocket_files luasocket_name luasocket_path)
    rom_add("${luasocket_name}" "${luasocket_path}")
endwhile()
# Teal compiler (programs/teal/, task 5.4a2): upstream's tl.lua and argparse.lua
# go to /sys/lualib as Lua 5.5 bytecode when the host has a 5.5 luac (loading
# the source of tl.lua takes ~6 s on the board), as source otherwise. /sys/sh/tl
# is upstream's CLI script run through programs/teal-port/tl.sed (see there).
set(teal_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/teal")
set(teal_port_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/teal-port")
find_program(luac55 NAMES luac5.5 luac55 luac HINTS "$ENV{HOME}/.local/lua55/bin")
set(luac55_ok FALSE)
if(luac55)
    execute_process(COMMAND "${luac55}" -v OUTPUT_VARIABLE luac55_version ERROR_QUIET)
    if(luac55_version MATCHES "^Lua 5\\.5")
        set(luac55_ok TRUE)
    endif()
endif()
# tl.lua goes in patched by teal-port/tl_lua.sed (5.4l): it loads the type-checked
# standard library from tl_stdlib.luac instead of checking it in every run.
set(teal_lib_dir "${CMAKE_CURRENT_BINARY_DIR}/teal/lib")
add_custom_command(OUTPUT "${teal_lib_dir}/tl.lua"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${teal_lib_dir}"
    COMMAND sed -f "${teal_port_dir}/tl_lua.sed" "${teal_dir}/tl.lua" > "${teal_lib_dir}/tl.lua"
    DEPENDS "${teal_dir}/tl.lua" "${teal_port_dir}/tl_lua.sed"
    COMMENT "tl.lua patched" VERBATIM)
set(teal_src_tl "${teal_lib_dir}/tl.lua")
set(teal_src_argparse "${teal_dir}/argparse.lua")
foreach(teal_lib IN ITEMS tl argparse)
    if(luac55_ok)
        set(teal_lib_out "${CMAKE_CURRENT_BINARY_DIR}/teal/${teal_lib}.luac")
        add_custom_command(OUTPUT "${teal_lib_out}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/teal"
            COMMAND "${luac55}" -s -o "${teal_lib_out}" "${teal_src_${teal_lib}}"
            DEPENDS "${teal_src_${teal_lib}}"
            COMMENT "luac ${teal_lib}.lua" VERBATIM)
        rom_add("lualib/${teal_lib}.lua" "${teal_lib_out}")
    else()
        rom_add("lualib/${teal_lib}.lua" "${teal_src_${teal_lib}}")
    endif()
endforeach()
if(NOT luac55_ok)
    message(WARNING "no Lua 5.5 luac found (~/.local/lua55/bin/luac): tl.lua goes into the ROM as source (slow to load)")
endif()
# The snapshot itself (5.4l): built by teal-port/tl_snapshot.lua with the PC's Lua 5.5
# on the patched tl.lua, then compiled. Without a Lua 5.5 there is none, and tl
# checks the standard library in every run as upstream does.
find_program(lua55 NAMES lua5.5 lua55 lua HINTS "$ENV{HOME}/.local/lua55/bin")
set(lua55_ok FALSE)
if(lua55)
    execute_process(COMMAND "${lua55}" -v OUTPUT_VARIABLE lua55_version ERROR_VARIABLE lua55_version)
    if(lua55_version MATCHES "^Lua 5\\.5")
        set(lua55_ok TRUE)
    endif()
endif()
if(luac55_ok AND lua55_ok)
    set(teal_snap_src "${CMAKE_CURRENT_BINARY_DIR}/teal/tl_stdlib.lua")
    set(teal_snap_out "${CMAKE_CURRENT_BINARY_DIR}/teal/tl_stdlib.luac")
    add_custom_command(OUTPUT "${teal_snap_out}"
        COMMAND ${CMAKE_COMMAND} -E env "LUA_PATH=${teal_lib_dir}/?.lua;;"
            "${lua55}" "${teal_port_dir}/tl_snapshot.lua" > "${teal_snap_src}"
        COMMAND "${luac55}" -s -o "${teal_snap_out}" "${teal_snap_src}"
        DEPENDS "${teal_lib_dir}/tl.lua" "${teal_port_dir}/tl_snapshot.lua"
        COMMENT "tl stdlib snapshot" VERBATIM)
    rom_add("lualib/tl_stdlib.luac" "${teal_snap_out}")
else()
    message(WARNING "no Lua 5.5 lua/luac found (~/.local/lua55/bin): no tl stdlib snapshot (each tl run checks the standard library, ~3 s)")
endif()
# Declarations of the Lua libraries (programs/lualib-decl/, task 5.4b): <module>.d.tl
# beside the module's .lua/.so, where tl finds them through package.path.
# A dotted module sits in folders like its .lua does (socket/http.d.tl).
set(teal_decl_dir "${CMAKE_CURRENT_LIST_DIR}/../../programs/lualib-decl")
file(GLOB_RECURSE teal_decls RELATIVE "${teal_decl_dir}" "${teal_decl_dir}/*.d.tl")
foreach(teal_decl IN LISTS teal_decls)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${teal_decl_dir}/${teal_decl}")
    rom_add("lualib/${teal_decl}" "${teal_decl_dir}/${teal_decl}")
endforeach()
set(teal_cli "${CMAKE_CURRENT_BINARY_DIR}/teal/tl")
add_custom_command(OUTPUT "${teal_cli}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/teal"
    COMMAND sed -f "${teal_port_dir}/tl.sed" "${teal_dir}/tl" > "${teal_cli}"
    DEPENDS "${teal_dir}/tl" "${teal_port_dir}/tl.sed"
    COMMENT "tl CLI" VERBATIM)
rom_add("sh/tl" "${teal_cli}")
# tl_refs.lua: the IDE's "Go to definition" helper (5.4g1), run as /sys/sh/lua /sys/lualib/tl_refs.lua FILE.
rom_add("lualib/tl_refs.lua" "${teal_port_dir}/tl_refs.lua")
# tl_run.lua: the `game` runner's type-check-and-run of a .tl script (5.4j).
rom_add("lualib/tl_run.lua" "${teal_port_dir}/tl_run.lua")
# tl_build.lua: the IDE's Play and Build to Lua of a Teal project: changed .tl files to .compiled/ (5.4k).
rom_add("lualib/tl_build.lua" "${teal_port_dir}/tl_build.lua")
# /sys/sh/sh/[ is test under its other name, sharing its bytes (test.c checks
# argv[0] for "[" and then wants a closing "]").
if(DEFINED sbase_test_path)
    rom_add("sh/[" "${sbase_test_path}")
endif()

# rom.bin: the image of /sys, flashed into the `rom` partition (kernel/partitions.csv)
# and mapped by the kernel at mount (fs/fs_rom.c). file(CONFIGURE) rewrites the
# manifest only when the list of files changes; mkrom.py rewrites rom.bin only
# when its bytes change, so a build with no change leaves it alone.
set(rom_manifest "${CMAKE_CURRENT_BINARY_DIR}/rom.manifest")
set(tests_tgz "${CMAKE_CURRENT_BINARY_DIR}/tests.tgz")
rom_add("tests.tgz" "${tests_tgz}")
file(CONFIGURE OUTPUT "${rom_manifest}" @ONLY CONTENT "@rom_manifest_text@")
# tests.tgz (16.59): the test programs, unpacked by the board runner to /sd/tests.
set(tests_manifest "${CMAKE_CURRENT_BINARY_DIR}/tests.manifest")
file(CONFIGURE OUTPUT "${tests_manifest}" @ONLY CONTENT "@tests_manifest_text@")
add_custom_command(OUTPUT "${tests_tgz}"
    COMMAND ${python} "${CMAKE_CURRENT_LIST_DIR}/../tools/mktests.py" "${tests_manifest}" "${tests_tgz}"
    DEPENDS "${tests_manifest}" ${tests_inputs} ${programs} "${CMAKE_CURRENT_LIST_DIR}/../tools/mktests.py"
    COMMENT "Packing the test programs"
    VERBATIM)
set(rom_bin "${CMAKE_BINARY_DIR}/rom.bin")
# One API number for the kernel and the image: ACE_API_VERSION in ace.h.
file(STRINGS "${ACE_SDK}/include/ace.h" ace_api_line REGEX "^#define ACE_API_VERSION [0-9]+")
string(REGEX MATCH "[0-9]+$" ACE_API_VERSION "${ace_api_line}")
if(NOT ACE_API_VERSION)
    message(FATAL_ERROR "sdk/include/ace.h: ACE_API_VERSION not found")
endif()
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/../fs/fs_rom.c" PROPERTIES
                            COMPILE_DEFINITIONS "FS_ROM_KERNEL_API=${ACE_API_VERSION}")
string(TIMESTAMP rom_built "%Y-%m-%d %H:%M")   # display only
partition_table_get_partition_info(rom_size "--partition-name rom" "size")
add_custom_command(OUTPUT "${rom_bin}"
    COMMAND ${python} "${CMAKE_CURRENT_LIST_DIR}/../tools/mkrom.py"
            --api ${ACE_API_VERSION} --built "${rom_built}" --max-size ${rom_size}
            "${rom_manifest}" "${rom_bin}"
    DEPENDS "${rom_manifest}" ${rom_inputs} ${programs} "${tests_tgz}" "${CMAKE_CURRENT_LIST_DIR}/../tools/mkrom.py"
    COMMENT "Writing the ROM image"
    VERBATIM)
add_custom_target(rom ALL DEPENDS "${rom_bin}")
esptool_py_flash_to_partition(flash rom "${rom_bin}")

# The loader's symbol table, from the same list the programs are checked
# against; regenerated whenever the list changes.
set(symbols_c "${CMAKE_CURRENT_BINARY_DIR}/loader_symbols.c")
add_custom_command(OUTPUT "${symbols_c}"
    COMMAND ${CMAKE_COMMAND} -D "SYMBOLS=${symbols_txt}" -D "OUT_C=${symbols_c}" -P "${symbols_cmake}"
    DEPENDS "${symbols_txt}" "${symbols_cmake}"
    COMMENT "Generating the loader's symbol table"
    VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE "${symbols_c}")
