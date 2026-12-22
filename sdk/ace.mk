# Ace of Clubs program SDK, make version. ace-program.cmake is the same
# recipe for CMake, with the reasons for each flag: change both together
# (`make test` in kernel/ builds sdk/example with each and fails if the two
# programs differ).
#
#   include path/to/sdk/ace.mk
#
#   build/hello: hello.c $(ACE_DEPS)
#   	$(ACE_LINK)
#
# $(ACE_LINK) compiles and links the rule's prerequisites (minus $(ACE_DEPS))
# into the ELF file $@ (stripped; $@.debug keeps the symbols). If the program
# uses a symbol the kernel does not export (symbols.txt), it fails and leaves
# no $@, so the next make tries again. Set per
# program, as target-specific variables:
#   ACE_STACK_SIZE   stack the process gets, in bytes (default 8 KB)
#   CFLAGS, LDFLAGS  added after the SDK's flags
#   LDLIBS           archives/objects to link, before libgcc
# A program that draws on the graphics card adds $(ACE_FORTUNA_CLIENT) to its
# prerequisites (see README.md, "Graphics"); a GUI program, a client of the
# window manager, adds $(ACE_WM_CLIENT) instead (README.md, "GUI programs").
#
#   ACE_USES         the SDK's shared libraries the program uses, by short
#                    name (ui, not libui.so.1): built on demand into
#                    $(ACE_BUILD)/ace-sdk/lib/ and linked with the ones they
#                    need; the board loads /sys/lib's copies at spawn
#
# A shared library of your own: $(ACE_LINK_LIBRARY) in a rule whose target is
# the versioned file (build/libhello.so.1; the soname is its file name). A
# program (or another library) that uses it lists the file among its
# prerequisites. Libraries share functions only: a program that uses a
# library's variable fails the build.
#
# A Lua C module the same way, with $(ACE_LINK_LUA_MODULE); the rule's target
# names the file (build/hello.so). Lua's headers (sdk/lua/) are on the include
# path, only luaopen_* is exported, and Lua's C API is allowed besides the
# kernel's names. No ACE_STACK_SIZE: a module runs on its program's stack.
#
# The compiler is the one ESP-IDF installs (xtensa-esp32s3-elf-gcc, on PATH
# after ESP-IDF's export.sh). Needs cmake for the symbol check.

# The includer's first rule stays the default goal (reset at the end).
ace_default_goal := $(.DEFAULT_GOAL)

ACE_SDK   := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
ACE_CC    ?= xtensa-esp32s3-elf-gcc
ACE_BUILD ?= build
ace_cross_prefix = $(patsubst %gcc,%,$(ACE_CC))

ACE_CFLAGS  = -std=gnu23 -Os -Wall -Wextra -mlongcalls -fPIC -ffunction-sections -fdata-sections \
              -I $(ACE_SDK)/include -I $(ACE_SDK)/fortuna_client -I $(ACE_SDK)/wm -I $(ACE_SDK)/service -I $(ACE_SDK)/ui -I $(ACE_SDK)/game -I $(ACE_SDK)/vterm/include -I $(ACE_SDK)/zlib/include -I $(ACE_SDK)/md4c -I $(ACE_SDK)/wav -I $(ACE_SDK)/mp3 -I $(ACE_SDK)/mod -I $(ACE_SDK)/xm -I $(ACE_SDK)/xm/compat -I $(ACE_SDK)/audiofile -I $(ACE_SDK)/util -I $(ACE_SDK)/http -I $(ACE_SDK)/mail -I $(ACE_SDK)/ftp -I $(ACE_SDK)/gopher -I $(ACE_SDK)/rss -I $(ACE_SDK)/yxml -I $(ACE_SDK)/gemini -I $(ACE_SDK)/cjson -I $(ACE_SDK)/stb -I $(ACE_SDK)/jpegdec -I $(ACE_SDK)/spng -I $(ACE_SDK)/image \
              -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1   # what zlib's ./configure would set (<zconf.h>)
ACE_LDFLAGS = -shared -nostdlib -nostartfiles -Wl,--gc-sections -Wl,-Bsymbolic \
              -Wl,-u,program_rodata_align
ACE_LIBGCC  = $(ACE_BUILD)/ace-sdk/libgcc.a
# The graphics card's client library (<fortuna_client.h>: fc_line()...,
# fc_parser_feed()): a program that draws adds it to its prerequisites;
# --gc-sections drops what it doesn't use.
ACE_FORTUNA_CLIENT := $(ACE_SDK)/fortuna_client/fortuna_client.c
# The window manager's client library (<wm_client.h>: wm_connect(),
# wm_draw()...), for GUI programs; it includes the card's client library.
ACE_WM_CLIENT := $(ACE_SDK)/wm/wm_client.c $(ACE_SDK)/wm/wm_proto.c $(ACE_FORTUNA_CLIENT)
# The service manager's client library (<service.h>: service_list(),
# service_start()...; task 3.14), for programs that control init's services.
ACE_SERVICE := $(ACE_SDK)/service/service_client.c $(ACE_SDK)/service/service_proto.c
# The widget library (<ui.h>: ui_init(), ui_window_new(), ui_run()...), for
# GUI programs with widgets; it includes the WM's client library.
# ACE_UI_ONLY is the widgets without the WM's client (libui.so.1's sources).
# ACE_UTIL_ART turns the art sheet's images into FVBs and runs (<art.h>, 9.15b).
ACE_UTIL_ART := $(ACE_SDK)/util/art.c
ACE_UI_ONLY := $(wildcard $(ACE_SDK)/ui/ui_*.c) $(ACE_UTIL_ART)
ACE_UI := $(ACE_UI_ONLY) $(ACE_WM_CLIENT)
# The game library (<game.h>: game_open(), game_run(), game_rect()...; task
# 9.17), for games; it includes the WM's client library.
# ACE_GAME_ONLY leaves the WM's client out, for a game that uses wm (ACE_USES).
# ACE_GAME_LIB is the game sources alone (libgame.so.1's, 16.58e).
ACE_GAME_LIB := $(wildcard $(ACE_SDK)/game/game_*.c)
ACE_GAME_ONLY := $(ACE_GAME_LIB)
ACE_GAME := $(ACE_GAME_ONLY) $(ACE_WM_CLIENT)
# The terminal emulator library (<vterm.h>: vterm_new(), vterm_input_write()...),
# libvterm unchanged: a program that parses escape sequences adds it to its
# prerequisites.
ACE_VTERM := $(wildcard $(ACE_SDK)/vterm/src/*.c)
# zlib unchanged (<zlib.h>: deflate, inflate, gzopen/gzdopen/gzread/gzwrite on
# fds): a program that compresses adds it to its prerequisites; zlib's sources
# warn under -Wall -Wextra, so build the program with -w.
ACE_ZLIB := $(wildcard $(ACE_SDK)/zlib/src/*.c)
# libgit2 1.9.7 unchanged (<git2.h>; 14.24, doc/developer/libgit2.md), with our
# glue in libgit2/ace/ and zlib: a program that uses git adds ACE_LIBGIT2 to its
# prerequisites and ACE_LIBGIT2_CFLAGS to its CFLAGS. Its sources warn under
# -Wall -Wextra, so build the program with -w as well.
ace_git := $(ACE_SDK)/libgit2
ACE_LIBGIT2_ONLY := $(wildcard $(ace_git)/src/libgit2/*.c $(ace_git)/src/libgit2/streams/*.c \
                          $(ace_git)/src/libgit2/transports/*.c $(ace_git)/src/util/*.c \
                          $(ace_git)/src/util/unix/*.c $(ace_git)/src/util/allocators/*.c \
                          $(ace_git)/src/util/hash/*.c $(ace_git)/src/util/hash/sha1dc/*.c \
                          $(ace_git)/src/util/hash/rfc6234/*.c $(ace_git)/deps/llhttp/*.c \
                          $(ace_git)/deps/pcre2/*.c $(ace_git)/deps/xdiff/*.c $(ace_git)/ace/*.c)
# ACE_LIBGIT2_ONLY leaves zlib out, for a program that uses z (16.58d).
ACE_LIBGIT2 := $(ACE_LIBGIT2_ONLY) $(ACE_ZLIB)
# _GNU_SOURCE: newlib's qsort_r is the GNU one only with it. compat.h declares
# the shims (ace/compat.c) in every file, so upstream's stay unchanged.
# int32_t is long here, int elsewhere: libgit2 mixes the two pointers, which
# GCC 14+ rejects by default.
ACE_LIBGIT2_CFLAGS := -D_GNU_SOURCE -include $(ace_git)/ace/compat.h -Wno-incompatible-pointer-types \
                      -I $(ace_git)/ace -I $(ace_git)/include -I $(ace_git)/src/util -I $(ace_git)/src/libgit2 \
                      -I $(ace_git)/deps/llhttp -I $(ace_git)/deps/pcre2 -I $(ace_git)/deps/xdiff
# The network helpers (<net_util.h>, 16.26a): connect with timeout, listen, accept.
ACE_UTIL_NET := $(ACE_SDK)/util/net_util.c
# Base64 (<b64.h>, 8.18a): ssh and the mail library.
ACE_UTIL_B64 := $(ACE_SDK)/util/b64.c
# The HTTP library (<url.h>, <http.h>): URLs and the HTTP/1.1 request builder and
# response parser, the blocking client (<http_client.h>) and the network helpers it uses.
# The Gopher library (gopher_url.h, gopher_menu.h, gopher_hist.h, gopher_net.h): URLs,
# menu and text parsing, history and the blocking fetch, and the network helpers it uses.
ACE_GOPHER := $(ACE_SDK)/gopher/gopher_url.c $(ACE_SDK)/gopher/gopher_menu.c $(ACE_SDK)/gopher/gopher_hist.c $(ACE_SDK)/gopher/gopher_net.c $(ACE_UTIL_NET)
# The feed library (<rss.h>, 17.14a): RSS, RDF and Atom on the vendored XML parser yxml.
ACE_RSS := $(ACE_SDK)/rss/rss.c $(ACE_SDK)/rss/rss_date.c $(ACE_SDK)/rss/rss_opml.c $(ACE_SDK)/rss/yxml_ace.c
# The Gemini library (gemini_url.h, gemini_resp.h, gemini_text.h, gemini_known.h, gemini_net.h, 17.19b):
# URLs, header, gemtext, trust-on-first-use store and the TLS fetch, and the network helpers it uses.
ACE_GEMINI := $(ACE_SDK)/gemini/gemini_url.c $(ACE_SDK)/gemini/gemini_resp.c $(ACE_SDK)/gemini/gemini_text.c $(ACE_SDK)/gemini/gemini_known.c $(ACE_SDK)/gemini/gemini_net.c $(ACE_UTIL_NET)
# cJSON (<cJSON.h>, 17.15a): JSON parser and printer, vendored unchanged (doc/developer/json.md).
ACE_CJSON := $(ACE_SDK)/cjson/cJSON.c
# ACE_HTTP_ONLY leaves zlib out, for a program that uses z (16.58d).
ACE_HTTP_ONLY := $(ACE_SDK)/http/url.c $(ACE_SDK)/http/http.c $(ACE_SDK)/http/http_client.c $(ACE_SDK)/http/http_pool.c $(ACE_SDK)/http/http_cookie.c $(ACE_SDK)/http/http_fetch.c $(ACE_UTIL_NET)
ACE_HTTP := $(ACE_HTTP_ONLY) $(ACE_ZLIB)
# The FTP library (<ftp.h>, <ftp_url.h>, <ftp_reply.h>, <ftp_list.h>, 17.2a): the session, the
# parsers and the network helpers it uses.
ACE_FTP := $(wildcard $(ACE_SDK)/ftp/ftp*.c) $(ACE_UTIL_NET)
# The mail library (<mime.h>, <imap_parse.h>, <imap.h>, 17.4a; 17.4b adds <smtp.h>, <compose.h>).
# 17.20a adds <nntp.h>.
ACE_MAIL := $(ACE_SDK)/mail/mime.c $(ACE_SDK)/mail/imap_parse.c $(ACE_SDK)/mail/mail_conn.c $(ACE_SDK)/mail/imap.c $(ACE_SDK)/mail/smtp.c $(ACE_SDK)/mail/compose.c $(ACE_SDK)/mail/nntp.c $(ACE_UTIL_B64) $(ACE_UTIL_NET)
# <path_util.h> and <file_util.h> (16.26b).
ACE_UTIL_PATH := $(ACE_SDK)/util/path_util.c
ACE_UTIL_FILE := $(ACE_SDK)/util/file_util.c
# <fmt_util.h>: size and date text (17.2c1).
ACE_UTIL_FMT := $(ACE_SDK)/util/fmt_util.c
# <bookmarks.h>: the bookmark list and its file (17.2e1).
ACE_UTIL_BM := $(ACE_SDK)/util/bookmarks.c
# <size_util.h> (14.25a).
ACE_UTIL_SIZE := $(ACE_SDK)/util/size_util.c
# <open_util.h>: which program opens a file, and open_file (17.2h1).
ACE_UTIL_OPEN := $(ACE_SDK)/util/open_util.c
# The WAV reader (<wav.h>, 11.10a): a program that reads WAV files adds it to its
# prerequisites.
ACE_WAV := $(ACE_SDK)/wav/wav.c
# The MP3 reader (<mp3.h>, 11.11b): the same, with minimp3; the decoder needs ~18 KB of stack.
ACE_MP3 := $(ACE_SDK)/mp3/mp3.c
# The image decoder (17.6a): stb_image (PNG, JPEG, GIF, BMP from memory; README.ace there). A program that decodes images adds it to its prerequisites.
ACE_STB := $(ACE_SDK)/stb/stb_image.c
# The scaled JPEG decoder (16.50a): JPEGDEC (<jpegdec.h>; README.ace there).
ACE_JPEGDEC := $(ACE_SDK)/jpegdec/jpegdec.c
# The PNG decoder that reads row by row (16.50a): libspng on our zlib (README.ace there).
ACE_SPNG := $(ACE_SDK)/spng/spng_ace.c $(ACE_ZLIB)
# The image library (<image.h>, 17.6b): any image file to an FVB picture in the card's 16 colors, with stb_image.
# ACE_IMAGE_ONLY leaves zlib out (libimage.so.1's sources, 16.58d).
ACE_IMAGE_ONLY := $(ACE_SDK)/image/image.c $(ACE_SDK)/image/image_scale.c $(ACE_SDK)/image/image_quant.c $(ACE_SDK)/image/image_fvb.c $(ACE_SDK)/image/image_jpeg.c $(ACE_SDK)/image/image_png.c $(ACE_JPEGDEC) $(ACE_SDK)/spng/spng_ace.c $(ACE_STB)
ACE_IMAGE := $(ACE_IMAGE_ONLY) $(ACE_ZLIB)
# The MOD reader (<mod.h>, 11.12a): micromod is #included by mod.c, so this is one source.
ACE_MOD := $(ACE_SDK)/mod/mod.c
# The XM reader (<xmfile.h>, 16.39c): libxm in four sources (README.ace there).
ACE_XM := $(ACE_SDK)/xm/xmfile.c $(ACE_SDK)/xm/libxm_xm.c $(ACE_SDK)/xm/libxm_load.c $(ACE_SDK)/xm/libxm_play.c
# One reader over both (<audiofile.h>, 11.11c): the usual entry for playing audio files.
ACE_AUDIOFILE := $(ACE_SDK)/audiofile/audiofile.c $(ACE_WAV) $(ACE_MP3) $(ACE_MOD) $(ACE_XM)
# The game library loads sounds through it (9.17h3).
ACE_GAME_ONLY += $(ACE_AUDIOFILE)
ACE_GAME += $(ACE_AUDIOFILE)
# The terminal widget (<ui_term.h>: ui_term_new(), ui_term_write()...): libvterm
# in a widget, with both libraries it needs.
# The _ONLY variants of the widget add-ons leave the widget library out, for
# a program that uses ui (ACE_USES, 16.58c).
ACE_UI_TERM_ONLY := $(wildcard $(ACE_SDK)/ui/term/*.c) $(ACE_VTERM)
ACE_UI_TERM := $(ACE_UI_TERM_ONLY) $(ACE_UI)
# The code editor (<ui_code.h>, 9.2.19): its text model and widget, with the
# widget library. Opt-in like the terminal; a program that edits code adds it
# to its prerequisites.
ACE_UI_CODE_ONLY := $(wildcard $(ACE_SDK)/ui/code/*.c) $(ACE_SDK)/regex/ace_regex.c
ACE_UI_CODE := $(ACE_UI_CODE_ONLY) $(ACE_UI)
# The Markdown view (9.2.18): the document model over md4c (unchanged, compiles
# warning-free), in a widget, with both libraries it needs. A program that shows
# Markdown adds it to its prerequisites.
# ACE_UI_VIEW_LIB is the view and md4c alone (libuiview.so.1's sources).
ACE_UI_VIEW_LIB := $(wildcard $(ACE_SDK)/ui/view/*.c) $(ACE_SDK)/md4c/md4c.c
ACE_UI_VIEW_ONLY := $(ACE_UI_VIEW_LIB) $(ACE_IMAGE)
ACE_UI_VIEW := $(ACE_UI_VIEW_ONLY) $(ACE_UI)
# The Organize Bookmarks dialog (<ui_bookmarks.h>, 17.2e1): with the list and the widget library.
ACE_UI_BM_ONLY := $(wildcard $(ACE_SDK)/ui/bm/*.c) $(ACE_UTIL_BM)
ACE_UI_BM := $(ACE_UI_BM_ONLY) $(ACE_UI)
ACE_DEPS    = $(ACE_LIBGCC) $(ACE_SDK)/rodata_align.c $(ACE_SDK)/symbols.txt $(wildcard $(ACE_SDK)/include/*.h $(ACE_SDK)/include/*/*.h) \
              $(ACE_SDK)/fortuna_client/fortuna_client.h $(wildcard $(ACE_SDK)/wm/*.h) $(wildcard $(ACE_SDK)/game/*.h $(ACE_SDK)/ui/*.h $(ACE_SDK)/ui/term/*.h $(ACE_SDK)/ui/code/*.h $(ACE_SDK)/ui/view/*.h) \
              $(wildcard $(ACE_SDK)/vterm/include/*.h $(ACE_SDK)/vterm/src/*.h $(ACE_SDK)/vterm/src/*.inc $(ACE_SDK)/vterm/src/encoding/*.inc) \
              $(wildcard $(ACE_SDK)/regex/*.h $(ACE_SDK)/regex/regex.c $(ACE_SDK)/md4c/*.h $(ACE_SDK)/util/*.h $(ACE_SDK)/http/*.h $(ACE_SDK)/mail/*.h $(ACE_SDK)/ftp/*.h $(ACE_SDK)/gopher/*.h $(ACE_SDK)/rss/*.h $(ACE_SDK)/yxml/yxml.h $(ACE_SDK)/gemini/*.h $(ACE_SDK)/cjson/cJSON.h $(ACE_SDK)/stb/stb_image.h $(ACE_SDK)/jpegdec/JPEGDEC.h $(ACE_SDK)/jpegdec/jpegdec.h $(ACE_SDK)/jpegdec/jpeg.inl $(ACE_SDK)/spng/spng.h $(ACE_SDK)/wav/wav.h $(ACE_SDK)/mp3/minimp3.h $(ACE_SDK)/mp3/mp3.h $(ACE_SDK)/mod/mod.h $(ACE_SDK)/mod/micromod.h $(ACE_SDK)/mod/micromod.c $(ACE_SDK)/xm/xmfile.h $(ACE_SDK)/xm/xm.h $(ACE_SDK)/xm/xm_config.h $(ACE_SDK)/xm/compat/stdbit.h $(ACE_SDK)/xm/src/xm_internal.h $(ACE_SDK)/xm/src/xm.c $(ACE_SDK)/xm/src/load.c $(ACE_SDK)/xm/src/play.c $(ACE_SDK)/audiofile/audiofile.h $(ACE_SDK)/zlib/include/*.h $(ACE_SDK)/zlib/src/*.h) \
              $(wildcard $(ACE_SDK)/libgit2/ace/*.h $(ACE_SDK)/libgit2/include/*.h $(ACE_SDK)/libgit2/include/git2/*.h) \
              $(wildcard $(ACE_SDK)/lua/*.h) $(ACE_SDK)/lua/lua-module.map

# The SDK's shared libraries (16.58; ace-program.cmake's ACE_SDK_LIBRARIES,
# the same entries): for each name, ACE_LIB_<name>_VERSION, _SOURCES and
# _NEEDS.
ACE_SDK_LIBRARIES := wm ui z image uiview uicode uiterm audio game
# The WM's client, its protocol and the card's client (16.58c).
ACE_LIB_wm_VERSION := 1
ACE_LIB_wm_SOURCES := $(ACE_WM_CLIENT)
ACE_LIB_wm_NEEDS :=
# The widget library (16.58c).
ACE_LIB_ui_VERSION := 1
ACE_LIB_ui_SOURCES := $(ACE_UI_ONLY)
ACE_LIB_ui_NEEDS := wm
# zlib (16.58d).
ACE_LIB_z_VERSION := 1
ACE_LIB_z_SOURCES := $(ACE_ZLIB)
ACE_LIB_z_NEEDS :=
# The image library with its decoders (16.58d).
ACE_LIB_image_VERSION := 1
ACE_LIB_image_SOURCES := $(ACE_IMAGE_ONLY)
ACE_LIB_image_NEEDS := z
# The document view and md4c (16.58d).
ACE_LIB_uiview_VERSION := 1
ACE_LIB_uiview_SOURCES := $(ACE_UI_VIEW_LIB)
ACE_LIB_uiview_NEEDS := ui image
# The code editor and its regex (16.58d).
ACE_LIB_uicode_VERSION := 1
ACE_LIB_uicode_SOURCES := $(ACE_UI_CODE_ONLY)
ACE_LIB_uicode_NEEDS := ui
# The terminal widget and libvterm (16.58d).
ACE_LIB_uiterm_VERSION := 1
ACE_LIB_uiterm_SOURCES := $(ACE_UI_TERM_ONLY)
ACE_LIB_uiterm_NEEDS := ui
# The audio file readers: wav, mp3, mod, xm (16.58e).
ACE_LIB_audio_VERSION := 1
ACE_LIB_audio_SOURCES := $(ACE_AUDIOFILE)
ACE_LIB_audio_NEEDS :=
# The game library (16.58e).
ACE_LIB_game_VERSION := 1
ACE_LIB_game_SOURCES := $(ACE_GAME_LIB)
ACE_LIB_game_NEEDS := audio wm

ace_lib_file = $(ACE_BUILD)/ace-sdk/lib/lib$(1).so.$(ACE_LIB_$(1)_VERSION)
# The names and every library they need, each once, breadth-first.
ace_lib_closure = $(if $(1),$(call ace_lib_closure_step,$(1),))
ace_lib_closure_step = $(if $(strip $(1)),$(call ace_lib_closure_step,$(wordlist 2,$(words $(1)),$(1)) $(if $(filter $(firstword $(1)),$(2)),,$(ACE_LIB_$(firstword $(1))_NEEDS)),$(2) $(if $(filter $(firstword $(1)),$(2)),,$(firstword $(1)))),$(strip $(2)))
ace_uses_files = $(foreach lib,$(call ace_lib_closure,$(ACE_USES)),$(call ace_lib_file,$(lib)))
# Shared libraries among a rule's prerequisites (yours), linked after the
# sources, as CMake's LIBS.
ace_so = $(filter %.so $(foreach n,1 2 3 4 5 6 7 8 9,%.so.$(n)),$(1))
ace_link_inputs = $(filter-out $(ACE_DEPS) $(call ace_so,$^),$^) $(ACE_SDK)/rodata_align.c \
    $(ace_uses_files) $(call ace_so,$^) $(LDLIBS) $(ACE_LIBGCC)
ace_check = cmake -D NM=$(ace_cross_prefix)nm -D ELF=$@.tmp -D NAME=$(@F) \
    -D "LIBRARIES=$(subst $(space),;,$(strip $(ace_uses_files) $(call ace_so,$^ $(LDLIBS))))"
ace_empty :=
space := $(ace_empty) $(ace_empty)
# Builds the SDK libraries the program uses (and the ones they need) first.
ace_build_uses = $(if $(ACE_USES),$(MAKE) --no-print-directory -f $(ACE_SDK)/ace.mk ACE_BUILD=$(ACE_BUILD) ACE_CC=$(ACE_CC) $(ace_uses_files))

ace_stack_flags = $(if $(ACE_STACK_SIZE),-Wl$(,)-z$(,)stack-size=$(ACE_STACK_SIZE) -Wl$(,)-z$(,)noexecstack)
, := ,

# Also the Xtensa property tables (.xt.prop, .xt.lit): only the linker and
# debuggers use them, and they were about a third of each file. The .debug
# file keeps them.
ace_strip_flags := --strip-unneeded -R .xt.prop -R .xt.lit

define ACE_LINK
@mkdir -p $(@D)
$(ace_build_uses)
$(ACE_CC) $(ACE_CFLAGS) $(CFLAGS) $(ACE_LDFLAGS) -e main $(ace_stack_flags) $(LDFLAGS) \
    -o $@.debug $(ace_link_inputs)
$(ace_cross_prefix)strip $(ace_strip_flags) -o $@.tmp $@.debug
$(ace_check) -P $(ACE_SDK)/check_program.cmake
mv $@.tmp $@
endef

define ACE_LINK_LUA_MODULE
@mkdir -p $(@D)
$(ace_build_uses)
$(ACE_CC) $(ACE_CFLAGS) -I $(ACE_SDK)/lua $(CFLAGS) $(ACE_LDFLAGS) \
    -Wl,--version-script=$(ACE_SDK)/lua/lua-module.map $(LDFLAGS) \
    -o $@.debug $(ace_link_inputs)
$(ace_cross_prefix)strip $(ace_strip_flags) -o $@.tmp $@.debug
$(ace_check) -D LUA_MODULE=ON -P $(ACE_SDK)/check_program.cmake
mv $@.tmp $@
endef

define ACE_LINK_LIBRARY
@mkdir -p $(@D)
$(ace_build_uses)
$(ACE_CC) $(ACE_CFLAGS) $(CFLAGS) $(ACE_LDFLAGS) -Wl,--exclude-libs,ALL -Wl,-soname,$(@F) $(LDFLAGS) \
    -o $@.debug $(ace_link_inputs)
$(ace_cross_prefix)strip $(ace_strip_flags) -o $@.tmp $@.debug
$(ace_check) -P $(ACE_SDK)/check_program.cmake
mv $@.tmp $@
endef

# One rule per SDK library, for ace_build_uses (and a program's ACE_USES).
define ace_sdk_library_rule
$(call ace_lib_file,$(1)): ACE_USES = $(ACE_LIB_$(1)_NEEDS)
$(call ace_lib_file,$(1)): CFLAGS = -w
# Order only: under make -j this make and a library's own nested one would
# otherwise build a needed library at the same time, over the same .tmp file.
$(call ace_lib_file,$(1)): $(ACE_LIB_$(1)_SOURCES) $(ACE_DEPS) | $(foreach n,$(ACE_LIB_$(1)_NEEDS),$(call ace_lib_file,$(n)))
	$$(ACE_LINK_LIBRARY)
endef
$(foreach lib,$(ACE_SDK_LIBRARIES),$(eval $(call ace_sdk_library_rule,$(lib))))

$(ACE_LIBGCC):
	@mkdir -p $(@D)
	$(ace_cross_prefix)objcopy -R .eh_frame $$($(ACE_CC) -print-libgcc-file-name) $@

.DEFAULT_GOAL := $(ace_default_goal)
