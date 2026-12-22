# Host unit tests: incremental and parallel. Run by `make test` / `make test-all`
# in kernel/ (kernel/Makefile calls this file as a sub-make with cwd = kernel/,
# so every path below is relative to kernel/).
#
# Each test is a block of variables; the generic rules at the end build its
# objects (with header dependencies), link it, run it and write a stamp
# build/host/<test>.ok. A test reruns only when its binary or a listed input
# changed. The output of a run is in build/host/<test>.log.
#
# To add a test, add one block and put its name in TESTS:
#
#   TESTS += test_path
#   test_path_SRC   = lib/test/test_path.c lib/path.c   # sources (compiled per test)
#   test_path_FLAGS = -I .                              # compile flags, after HOST_CFLAGS
#   # optional:
#   #   test_x_LDFLAGS = -Wl,--wrap=poll   link flags
#   #   test_x_LIBS    = $(B)/libui.a      archives/objects linked after the sources
#   #   test_x_LDLIBS  = -lm               system libraries
#   #   test_x_DEPS    = file ...          other inputs the test reads (rerun when they change)
#   #   test_x_ARGS    = args ...          command-line arguments of the run

B            = $(HOST_BUILD)
$(shell mkdir -p $(HOST_BUILD))
HOST_CFLAGS  = -std=c11 -Wall -Wextra -Werror -g
# The XM reader over libxm (16.39c), for the tests that link <audiofile.h>.
XM_SRC   = ../sdk/xm/xmfile.c ../sdk/xm/libxm_xm.c ../sdk/xm/libxm_load.c ../sdk/xm/libxm_play.c
XM_FLAGS = -I ../sdk/xm -I ../sdk/xm/compat -Wno-error

VTERM_HOST_CFLAGS = -std=c99 -g -w -I ../sdk/vterm/include

# --- Generic rules ----------------------------------------------------------

# One object of <1> (a test or library) from source <2>; the object name keeps
# the source path ("/" becomes "__") so two sources never collide.
define OBJ_RULE
$(B)/obj/$(1)/$(subst /,__,$(2)).o: $(2)
	@mkdir -p $$(@D)
	cc $(or $($(1)_BASE),$(HOST_CFLAGS)) $($(1)_FLAGS) -MMD -MP -c -o $$@ $$<
endef

define OBJS
$(foreach s,$($(1)_SRC),$(B)/obj/$(1)/$(subst /,__,$(s)).o)
endef

# A static library <1>: build/host/<1>.a from <1>_SRC.
define LIB_RULE
$(foreach s,$($(1)_SRC),$(eval $(call OBJ_RULE,$(1),$(s))))
$(B)/$(1).a: $(call OBJS,$(1))
	rm -f $$@
	ar rcs $$@ $$^
endef

# A test <1>: link, then run into a stamp. Each test runs under a cap on its
# address space and on its time, so a runaway test fails by itself instead of
# freezing the machine (the Pi's hardware watchdog reboots it when memory runs
# out: 16.57). Override with `make test TEST_VMEM_KB=...`.
TEST_VMEM_KB  ?= 393216
TEST_TIMEOUT  ?= 120
define TEST_RULE
$(foreach s,$($(1)_SRC),$(eval $(call OBJ_RULE,$(1),$(s))))
$(B)/$(1): $(call OBJS,$(1)) $($(1)_LIBS)
	cc $(HOST_CFLAGS) $($(1)_FLAGS) $($(1)_LDFLAGS) -o $$@ $(call OBJS,$(1)) $($(1)_LIBS) $($(1)_LDLIBS)
$(B)/$(1).ok: $(B)/$(1) $($(1)_DEPS)
	@if ( ulimit -v $(TEST_VMEM_KB); timeout $(TEST_TIMEOUT) $(B)/$(1) $($(1)_ARGS) ) > $(B)/$(1).log 2>&1; then echo "PASS $(1)"; touch $$@; \
	else echo "FAIL $(1) (exit $$?; cap $(TEST_VMEM_KB) KB of memory, $(TEST_TIMEOUT) s)"; cat $(B)/$(1).log; rm -f $$@; exit 1; fi
endef

# --- Shared libraries -------------------------------------------------------

# The widget library's sources for the ui host tests (sdk/ui/test/).
# ui_texttheme.c needs ace_config_*: only libui.a has it (archive members are pulled on demand), not the tests that link the sources.
UI_HOST_SRC = $(filter-out %/ui_backend_wm.c %/ui_fileicons.c %/ui_texttheme.c,$(wildcard ../sdk/ui/ui_*.c)) ../sdk/util/art.c
UI_INC      = -idirafter ../sdk/include -I ../sdk/ui -I ../sdk/ui/test -I ../sdk/wm -I ../sdk/fortuna_client -I ../sdk/util

libui_SRC   = $(UI_HOST_SRC) ../sdk/ui/ui_texttheme.c ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c
libui_FLAGS = -std=c2x -D_DEFAULT_SOURCE $(UI_INC)
# fake_backend.c defines __wrap_poll: linked as an object, never from the archive
# (an archive member is only pulled for a symbol already undefined).
libui_OBJ_SRC = ../sdk/ui/test/fake_backend.c
FAKE_BACKEND  = $(B)/obj/libui/$(subst /,__,$(libui_OBJ_SRC)).o
$(eval $(call OBJ_RULE,libui,$(libui_OBJ_SRC)))
UI_LIBS     = $(FAKE_BACKEND) $(B)/libui.a
UI_LDFLAGS  = -Wl,--wrap=poll

# The vendored Lua as a host library (without lua.c), for the Lua binding's tests.
liblua_SRC  = $(filter-out ../programs/sh/lua/lua.c,$(wildcard ../programs/sh/lua/*.c))
liblua_BASE = -O1 -w -std=gnu11 -DLUA_USE_LINUX

libvterm_SRC  = $(wildcard ../sdk/vterm/src/*.c)
libvterm_BASE = $(VTERM_HOST_CFLAGS)

libz_SRC   = $(wildcard ../sdk/zlib/src/*.c)
libz_BASE  = -std=gnu11 -g -w -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../sdk/zlib/include

# Monocypher (sdk/monocypher/, upstream unchanged) for the SSH client's tests.
libmonocypher_SRC  = ../sdk/monocypher/monocypher.c ../sdk/monocypher/monocypher-ed25519.c
libmonocypher_BASE = -std=c99 -g -w

LIBS = libui liblua libvterm libz libmonocypher

# --- Tests ------------------------------------------------------------------

TESTS += test_tty
test_tty_SRC   = drivers/tty/test/test_tty.c drivers/tty/tty_escape.c drivers/tty/tty_ldisc.c \
                 drivers/tty/tty_queue.c drivers/tty/tty_report.c lib/utf8.c
test_tty_FLAGS = -I . -I drivers/tty

TESTS += test_pty_ring
test_pty_ring_SRC   = drivers/tty/test/test_pty_ring.c drivers/tty/pty_ring.c
test_pty_ring_FLAGS = -I drivers/tty

TESTS += test_kshell
test_kshell_SRC   = kshell/test/test_kshell.c kshell/kshell_line.c kshell/kshell_parse.c \
                    kshell/kshell_format.c kshell/kshell_banner.c lib/utf8.c
test_kshell_FLAGS = -I . -I kshell

TESTS += test_edbuf
test_edbuf_SRC   = kshell/test/test_edbuf.c kshell/kshell_edbuf.c
test_edbuf_FLAGS = -I . -I kshell

TESTS += test_utf8
test_utf8_SRC   = lib/test/test_utf8.c lib/utf8.c
test_utf8_FLAGS = -I .

TESTS += test_path
test_path_SRC   = lib/test/test_path.c lib/path.c
test_path_FLAGS = -I .

TESTS += test_file
test_file_SRC   = file/test/test_file.c file/file.c file/file_vfs.c file/file_dir.c file/file_mem.c
test_file_FLAGS = -D_DEFAULT_SOURCE -I . -I file

TESTS += test_pipe_buf
test_pipe_buf_SRC   = file/test/test_pipe_buf.c file/pipe_buf.c
test_pipe_buf_FLAGS = -I . -I file

TESTS += test_mq_buf
test_mq_buf_SRC   = ipc/test/test_mq_buf.c ipc/mq_buf.c
test_mq_buf_FLAGS = -I . -I ipc

TESTS += test_mix
test_mix_SRC   = audio/test/test_mix.c audio/mix.c
test_mix_FLAGS = -I . -I audio

TESTS += test_sweep
test_sweep_SRC   = audio/test/test_sweep.c audio/sweep_gen.c
test_sweep_FLAGS = -I . -I audio
test_sweep_LDLIBS = -lm

TESTS += test_beep
test_beep_SRC   = audio/test/test_beep.c audio/beep_gen.c
test_beep_FLAGS = -I . -I audio
test_beep_LDLIBS = -lm

TESTS += test_synth
test_synth_SRC   = audio/test/test_synth.c audio/synth_core.c
test_synth_FLAGS = -I . -I audio
test_synth_LDLIBS = -lm

TESTS += test_pcm
test_pcm_SRC   = audio/test/test_pcm.c audio/pcm_conv.c audio/pcm_ring.c
test_pcm_FLAGS = -I . -I audio

TESTS += test_compat
test_compat_SRC   = ../programs/sbase-port/test/test_compat.c ../programs/sbase-port/ace_compat.c
test_compat_FLAGS = -Wno-nonnull-compare -D_POSIX_C_SOURCE=200809L -I ../programs/sbase-port

TESTS += test_fs
test_fs_SRC   = fs/test/test_fs.c fs/fs_mbr.c
test_fs_FLAGS = -I . -I fs

TESTS += test_fs_rom
test_fs_rom_SRC   = fs/test/test_fs_rom.c fs/fs_rom_dir.c
test_fs_rom_FLAGS = -I . -I fs
test_fs_rom_ARGS  = $(B)/rom_fixture.img
test_fs_rom_DEPS  = $(B)/rom_fixture.img

# mkrom.py's output for a fixture manifest: the reader test parses it.
$(B)/rom_fixture.img: tools/mkrom.py fs/test/rom_fixture/manifest.txt $(wildcard fs/test/rom_fixture/*)
	python3 -B tools/mkrom.py --api 5 --built "2026-01-02 03:04" fs/test/rom_fixture/manifest.txt $@

TESTS += test_fs_fds
test_fs_fds_SRC   = fs/test/test_fs_fds.c fs/fs_fds.c
test_fs_fds_FLAGS = -I . -I fs

TESTS += test_ds1307
test_ds1307_SRC   = drivers/ds1307/test/test_ds1307.c drivers/ds1307/ds1307_regs.c
test_ds1307_FLAGS = -I . -I drivers/ds1307

TESTS += test_gpu_flow
test_gpu_flow_SRC   = drivers/gpu/test/test_gpu_flow.c drivers/gpu/gpu_flow.c
test_gpu_flow_FLAGS = -I . -I drivers/gpu

TESTS += test_gfx_events
test_gfx_events_SRC   = gfx/test/test_gfx_events.c gfx/gfx_events.c
test_gfx_events_FLAGS = -I . -I gfx

TESTS += test_gfx_clock
test_gfx_clock_SRC   = gfx/test/test_gfx_clock.c gfx/gfx_clock.c
test_gfx_clock_FLAGS = -I . -I gfx

TESTS += test_clock
test_clock_SRC   = clock/test/test_clock.c clock/clock_parse.c
test_clock_FLAGS = -I . -I clock

TESTS += test_proc_table
test_proc_table_SRC   = proc/test/test_proc_table.c proc/proc_table.c proc/proc_env.c mem/mem.c
test_proc_table_FLAGS = -I . -I proc -I mem

TESTS += test_proc_memparts
test_proc_memparts_SRC   = proc/test/test_proc_memparts.c proc/proc_memparts.c
test_proc_memparts_FLAGS = -I . -I proc -I ../sdk/include

TESTS += test_proc_fd
test_proc_fd_SRC   = proc/test/test_proc_fd.c proc/proc_fd.c
test_proc_fd_FLAGS = -I . -I proc

TESTS += test_proc_shebang
test_proc_shebang_SRC   = proc/test/test_proc_shebang.c proc/proc_shebang.c
test_proc_shebang_FLAGS = -I . -I proc

TESTS += test_proc_i2c_policy
test_proc_i2c_policy_SRC   = proc/test/test_proc_i2c_policy.c proc/proc_i2c_policy.c
test_proc_i2c_policy_FLAGS = -I . -I proc

TESTS += test_proc_stack
test_proc_stack_SRC   = proc/test/test_proc_stack.c proc/proc_stack.c
test_proc_stack_FLAGS = -I . -I proc

TESTS += test_proc_env
test_proc_env_SRC   = proc/test/test_proc_env.c proc/proc_env.c
test_proc_env_FLAGS = -I . -I proc

TESTS += test_proc_sig
test_proc_sig_SRC   = proc/test/test_proc_sig.c proc/proc_sig.c
test_proc_sig_FLAGS = -D_DEFAULT_SOURCE -I . -I proc

TESTS += test_mem
test_mem_SRC   = mem/test/test_mem.c mem/mem.c
test_mem_FLAGS = -I . -I mem

TESTS += test_loader_symbols
test_loader_symbols_SRC   = loader/test/test_loader_symbols.c loader/loader_symbols.c
test_loader_symbols_FLAGS = -I . -I loader

TESTS += test_sh
test_sh_SRC   = ../programs/sh/sh/test/test_sh.c ../programs/sh/sh/sh_parse.c ../programs/sh/sh/sh_expand.c
test_sh_FLAGS = -I ../programs/sh/sh

TESTS += test_alias
test_alias_SRC   = ../programs/sh/sh/test/test_alias.c ../programs/sh/sh/sh_alias.c
test_alias_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/sh

TESTS += test_ping
test_ping_SRC   = ../programs/sh/ping/test/test_ping.c ../programs/sh/ping/ping_icmp.c
test_ping_FLAGS = -I ../programs/sh/ping

TESTS += test_ps
test_ps_SRC   = ../programs/sh/ps/test/test_ps.c ../programs/sh/ps/ps_format.c
test_ps_FLAGS = -I ../programs/sh/ps -I ../sdk/include

TESTS += test_web
test_web_SRC   = ../programs/wm/web/test/test_web.c ../programs/wm/web/web_util.c ../sdk/http/url.c
test_web_FLAGS = -I ../programs/wm/web -I ../sdk/http

TESTS += test_web_cache
test_web_cache_SRC   = ../programs/wm/web/test/test_web_cache.c ../programs/wm/web/web_cache.c
test_web_cache_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/web

TESTS += test_web_pages
test_web_pages_SRC   = ../programs/wm/web/test/test_web_pages.c ../programs/wm/web/web_pages.c ../programs/wm/web/web_util.c ../sdk/http/url.c
test_web_pages_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/web -I ../sdk/http

TESTS += test_mdview
test_mdview_SRC   = ../programs/wm/mdview/test/test_mdview.c ../programs/wm/mdview/mdview_link.c
test_mdview_FLAGS = -I ../programs/wm/mdview

TESTS += test_imgview
test_imgview_SRC   = ../programs/wm/imgview/test/test_imgview.c ../programs/wm/imgview/iv_core.c
test_imgview_FLAGS = -I ../programs/wm/imgview

TESTS += test_help_tree
test_help_tree_SRC   = ../programs/wm/help/test/test_help_tree.c ../programs/wm/help/help_tree.c ../sdk/md4c/md4c.c
test_help_tree_FLAGS = -I ../programs/wm/help -I ../sdk/md4c -DDOC_DIR=\"../doc\"
test_help_tree_DEPS  = $(shell find ../doc -name '*.md')

TESTS += test_files
test_files_SRC   = ../programs/wm/files/test/test_files.c ../programs/wm/files/files_path.c \
                   ../programs/wm/files/files_ops.c ../programs/wm/files/files_clip.c ../programs/wm/files/files_sort.c ../sdk/util/fmt_util.c \
                   ../sdk/util/path_util.c
test_files_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/files -I ../sdk/util

TESTS += test_pixed
test_pixed_SRC   = ../programs/wm/pixed/test/test_pixed.c ../programs/wm/pixed/px_image.c ../programs/wm/pixed/px_fvb.c \
                   ../programs/wm/pixed/px_file.c ../programs/wm/pixed/px_tools.c ../programs/wm/pixed/px_undo.c \
                   ../programs/wm/pixed/px_text.c ../programs/wm/pixed/px_runs.c
test_pixed_FLAGS = -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../programs/wm/pixed -I ../sdk/zlib/include
test_pixed_LIBS  = $(B)/libz.a

TESTS += test_notepad
test_notepad_SRC   = ../programs/wm/notepad/test/test_notepad.c ../programs/wm/notepad/np_text.c ../programs/wm/notepad/np_file.c
test_notepad_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/notepad

TESTS += test_hexedit
test_hexedit_SRC   = ../programs/wm/hexedit/test/test_hexedit.c ../programs/wm/hexedit/hx_core.c ../programs/wm/hexedit/hx_file.c
test_hexedit_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/hexedit

TESTS += test_term_settings
test_term_settings_SRC   = ../programs/wm/term/test/test_term_settings.c ../programs/wm/term/term_settings.c
test_term_settings_FLAGS = -I ../programs/wm/term

TESTS += test_nc_args
test_nc_args_SRC   = ../programs/sh/nc/test/test_nc_args.c ../programs/sh/nc/nc_args.c
test_nc_args_FLAGS = -I ../programs/sh/nc

TESTS += test_telnet_proto
test_telnet_proto_SRC   = ../programs/sh/telnet/test/test_telnet_proto.c ../programs/sh/telnet/telnet_proto.c
test_telnet_proto_FLAGS = -I ../programs/sh/telnet

TESTS += test_ssh_crypto
test_ssh_crypto_SRC   = ../programs/lib/ssh/test/test_ssh_crypto.c ../programs/lib/ssh/sha256.c \
                        ../programs/lib/ssh/wire.c ../programs/lib/ssh/cipher.c ../programs/lib/ssh/kex.c \
                        ../sdk/util/b64.c ../programs/lib/ssh/fingerprint.c
test_ssh_crypto_FLAGS = -D_DEFAULT_SOURCE -I ../programs/lib/ssh -I ../sdk/util -I ../sdk/monocypher
test_ssh_crypto_LIBS  = $(B)/libmonocypher.a

TESTS += test_ssh_proto
test_ssh_proto_SRC   = ../programs/sh/ssh/test/test_ssh_proto.c ../programs/sh/ssh/ssh_proto.c \
                       ../programs/sh/ssh/ssh_conn.c ../programs/sh/ssh/known_hosts.c ../programs/lib/ssh/sha256.c \
                       ../programs/lib/ssh/wire.c ../programs/lib/ssh/cipher.c ../programs/lib/ssh/kex.c \
                       ../programs/lib/ssh/ssh_packet.c ../sdk/util/b64.c ../programs/lib/ssh/fingerprint.c
test_ssh_proto_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/ssh -I ../programs/lib/ssh -I ../sdk/util -I ../sdk/monocypher
test_ssh_proto_LIBS  = $(B)/libmonocypher.a

TESTS += test_sshd_proto
test_sshd_proto_SRC   = ../programs/lib/ssh/test/test_sshd_proto.c ../programs/lib/ssh/sshd_proto.c \
                        ../programs/lib/ssh/sshd_conn.c \
                        ../programs/lib/ssh/hostkey_file.c ../programs/sh/ssh/ssh_proto.c ../programs/sh/ssh/ssh_conn.c \
                        ../programs/lib/ssh/sha256.c ../programs/lib/ssh/wire.c ../programs/lib/ssh/cipher.c \
                        ../programs/lib/ssh/kex.c ../programs/lib/ssh/ssh_packet.c ../sdk/util/b64.c \
                        ../programs/lib/ssh/fingerprint.c
test_sshd_proto_FLAGS = -D_DEFAULT_SOURCE -I ../programs/lib/ssh -I ../programs/sh/ssh -I ../sdk/util -I ../sdk/monocypher
test_sshd_proto_LIBS  = $(B)/libmonocypher.a

TESTS += test_ssh_args
test_ssh_args_SRC   = ../programs/sh/ssh/test/test_ssh_args.c ../programs/sh/ssh/ssh_args.c ../programs/sh/ssh/ssh_escape.c
test_ssh_args_FLAGS = -I ../programs/sh/ssh

TESTS += test_remote
test_remote_SRC   = ../programs/lib/remote/test/test_remote.c ../programs/lib/remote/remote.c
test_remote_FLAGS = -I ../programs/lib/remote

TESTS += test_sshd_keys
test_sshd_keys_SRC   = ../programs/sh/sshd/test/test_sshd_keys.c ../programs/sh/sshd/sshd_keys.c ../sdk/util/b64.c
test_sshd_keys_FLAGS = -I ../programs/sh/sshd -I ../sdk/util

TESTS += test_sftp
test_sftp_SRC   = ../programs/sh/sshd/test/test_sftp.c ../programs/sh/sshd/sftp.c ../programs/sh/sshd/sftp_path.c
test_sftp_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/sshd

TESTS += test_telnetd_auth
test_telnetd_auth_SRC   = ../programs/sh/telnetd/test/test_telnetd_auth.c ../programs/sh/telnetd/telnetd_auth.c \
                          ../programs/lib/remote/remote.c
test_telnetd_auth_FLAGS = -I ../programs/sh/telnetd -I ../programs/lib/remote

TESTS += test_telnetd_proto
test_telnetd_proto_SRC   = ../programs/sh/telnetd/test/test_telnetd_proto.c ../programs/sh/telnetd/telnetd_proto.c
test_telnetd_proto_FLAGS = -I ../programs/sh/telnetd

TESTS += test_httpd_path
test_httpd_path_SRC   = ../programs/sh/httpd/test/test_httpd_path.c ../programs/sh/httpd/httpd_path.c
test_httpd_path_FLAGS = -I ../programs/sh/httpd

TESTS += test_httpd_req
test_httpd_req_SRC   = ../programs/sh/httpd/test/test_httpd_req.c ../programs/sh/httpd/httpd_req.c \
                       ../programs/sh/httpd/httpd_path.c ../programs/lib/remote/remote.c
test_httpd_req_FLAGS = -I ../programs/sh/httpd -I ../programs/lib/remote

TESTS += test_httpd_list
test_httpd_list_SRC   = ../programs/sh/httpd/test/test_httpd_list.c ../programs/sh/httpd/httpd_list.c \
                        ../programs/sh/httpd/httpd_path.c
test_httpd_list_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/httpd

TESTS += test_httpd_fs
test_httpd_fs_SRC   = ../programs/sh/httpd/test/test_httpd_fs.c ../programs/sh/httpd/httpd_fs.c
test_httpd_fs_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/httpd

TESTS += test_gopher
test_gopher_SRC   = ../programs/sh/gopher/test/test_gopher.c ../programs/sh/gopher/gopher_text.c
test_gopher_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/gopher

TESTS += test_cjson
test_cjson_SRC   = ../sdk/cjson/test/test_cjson.c ../sdk/cjson/cJSON.c
test_cjson_FLAGS = -I ../sdk/cjson

TESTS += test_gopher_lib
test_gopher_lib_SRC   = ../sdk/gopher/test/test_gopher_lib.c ../sdk/gopher/gopher_url.c \
                        ../sdk/gopher/gopher_menu.c ../sdk/gopher/gopher_hist.c
test_gopher_lib_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/gopher

TESTS += test_rss
test_rss_SRC   = ../sdk/rss/test/test_rss.c ../sdk/rss/rss.c ../sdk/rss/rss_date.c ../sdk/rss/rss_opml.c ../sdk/rss/yxml_ace.c
test_rss_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/rss -I ../sdk/yxml
test_rss_ARGS  = ../sdk/rss/test/feeds

TESTS += test_rss_page
test_rss_page_SRC     = ../programs/wm/rss/test/test_rss_page.c ../programs/wm/rss/rss_page.c ../sdk/ui/view/view_html.c ../sdk/ui/view/html_tok.c \
                        ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_rss_page_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -I ../programs/wm/rss -I ../sdk/rss -I ../sdk/ui/view -I ../sdk/md4c

TESTS += test_rss_read
test_rss_read_SRC   = ../programs/wm/rss/test/test_rss_read.c ../programs/wm/rss/rss_read.c
test_rss_read_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/rss

TESTS += test_rss_images
test_rss_images_SRC   = ../programs/wm/rss/test/test_rss_images.c ../programs/wm/rss/rss_images.c ../sdk/http/url.c
test_rss_images_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/rss -I ../sdk/http

TESTS += test_rss_job
test_rss_job_SRC   = ../programs/wm/rss/test/test_rss_job.c ../programs/wm/rss/rss_job.c ../sdk/rss/rss.c ../sdk/rss/rss_date.c ../sdk/rss/rss_opml.c ../sdk/rss/yxml_ace.c \
                     ../sdk/http/http_client.c ../sdk/http/http.c ../sdk/http/http_pool.c ../sdk/http/http_cookie.c ../sdk/http/url.c ../sdk/util/net_util.c
test_rss_job_LIBS  = $(B)/libz.a
test_rss_job_FLAGS = -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../programs/wm/rss -I ../sdk/rss -I ../sdk/yxml -I ../sdk/zlib/include -I ../sdk/http -I ../sdk/util -I ../sdk/http/test/include -pthread

TESTS += test_gemini_lib
test_gemini_lib_SRC   = ../sdk/gemini/test/test_gemini_lib.c ../sdk/gemini/gemini_url.c ../sdk/gemini/gemini_resp.c \
                        ../sdk/gemini/gemini_text.c ../sdk/gemini/gemini_known.c
test_gemini_lib_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/gemini

TESTS += test_gemini_md
test_gemini_md_SRC   = ../programs/wm/gemini/test/test_gemini_md.c ../programs/wm/gemini/gemini_md.c \
                       ../sdk/gemini/gemini_url.c ../sdk/gemini/gemini_resp.c ../sdk/gemini/gemini_text.c \
                       ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_gemini_md_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../programs/wm/gemini -I ../sdk/gemini -I ../sdk/ui/view -I ../sdk/md4c

TESTS += test_gemini_hist
test_gemini_hist_SRC   = ../programs/wm/gemini/test/test_gemini_hist.c ../programs/wm/gemini/gemini_hist.c
test_gemini_hist_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/gemini

TESTS += test_gemini_info
test_gemini_info_SRC   = ../programs/wm/gemini/test/test_gemini_info.c ../programs/wm/gemini/gemini_info.c
test_gemini_info_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/gemini

TESTS += test_weather_api
test_weather_api_SRC   = ../programs/wm/weather/test/test_weather_api.c ../programs/wm/weather/weather_api.c ../sdk/cjson/cJSON.c
test_weather_api_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/weather -I ../sdk/cjson
test_weather_api_LDLIBS = -lm

TESTS += test_weather_places
test_weather_places_SRC   = ../programs/wm/weather/test/test_weather_places.c ../programs/wm/weather/weather_places.c
test_weather_places_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/weather
test_weather_places_LDLIBS = -lm

TESTS += test_weather_fmt
test_weather_fmt_SRC   = ../programs/wm/weather/test/test_weather_fmt.c ../programs/wm/weather/weather_fmt.c ../programs/wm/weather/weather_api.c ../sdk/cjson/cJSON.c
test_weather_fmt_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/weather -I ../sdk/cjson
test_weather_fmt_LDLIBS = -lm

TESTS += test_weather_icons
test_weather_icons_SRC   = ../programs/wm/weather/test/test_weather_icons.c ../programs/wm/weather/weather_art_data.c ../sdk/util/art.c
test_weather_icons_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/weather -I ../sdk/util
test_weather_icons_LDLIBS = -lm

TESTS += test_weather_chart_geom
test_weather_chart_geom_SRC   = ../programs/wm/weather/test/test_weather_chart_geom.c ../programs/wm/weather/weather_chart_geom.c
test_weather_chart_geom_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/weather
test_weather_chart_geom_LDLIBS = -lm

TESTS += test_news_api
test_news_api_SRC   = ../programs/wm/news/test/test_news_api.c ../programs/wm/news/news_api.c ../sdk/cjson/cJSON.c
test_news_api_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/news -I ../sdk/cjson

TESTS += test_news_job
test_news_job_SRC   = ../programs/wm/news/test/test_news_job.c ../programs/wm/news/news_job.c \
                      ../sdk/http/http_client.c ../sdk/http/http.c ../sdk/http/http_pool.c ../sdk/http/http_cookie.c ../sdk/http/url.c ../sdk/util/net_util.c
test_news_job_LIBS  = $(B)/libz.a
test_news_job_FLAGS = -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../programs/wm/news -I ../sdk/zlib/include -I ../sdk/http -I ../sdk/util -I ../sdk/http/test/include -pthread

TESTS += test_news_page
test_news_page_SRC   = ../programs/wm/news/test/test_news_page.c ../programs/wm/news/news_page.c ../sdk/ui/view/view_html.c ../sdk/ui/view/html_tok.c \
                       ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_news_page_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../programs/wm/news -I ../sdk/ui/view -I ../sdk/md4c

TESTS += test_wiki_api
test_wiki_api_SRC   = ../programs/wm/wiki/test/test_wiki_api.c ../programs/wm/wiki/wiki_api.c ../sdk/cjson/cJSON.c
test_wiki_api_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/wiki -I ../sdk/cjson

TESTS += test_wiki_clean
test_wiki_clean_SRC   = ../programs/wm/wiki/test/test_wiki_clean.c ../programs/wm/wiki/wiki_clean.c
test_wiki_clean_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/wiki

TESTS += test_wiki_sections
test_wiki_sections_SRC   = ../programs/wm/wiki/test/test_wiki_sections.c ../programs/wm/wiki/wiki_sections.c ../programs/wm/wiki/wiki_clean.c ../programs/wm/wiki/wiki_api.c ../sdk/cjson/cJSON.c
test_wiki_sections_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/wiki -I ../sdk/cjson

TESTS += test_wiki_cache
test_wiki_cache_SRC   = ../programs/wm/wiki/test/test_wiki_cache.c ../programs/wm/wiki/wiki_cache.c ../programs/wm/wiki/wiki_sections.c ../programs/wm/wiki/wiki_clean.c
test_wiki_cache_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/wiki

TESTS += test_wiki_imgcache
test_wiki_imgcache_SRC   = ../programs/wm/wiki/test/test_wiki_imgcache.c ../programs/wm/wiki/wiki_imgcache.c
test_wiki_imgcache_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/wiki

TESTS += test_wiki_hist
test_wiki_hist_SRC   = ../programs/wm/wiki/test/test_wiki_hist.c ../programs/wm/wiki/wiki_hist.c
test_wiki_hist_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/wiki

TESTS += test_wiki_tabs
test_wiki_tabs_SRC   = ../programs/wm/wiki/test/test_wiki_tabs.c ../programs/wm/wiki/wiki_tabs.c ../programs/wm/wiki/wiki_hist.c
test_wiki_tabs_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/wiki

TESTS += test_gopher_md
test_gopher_md_SRC   = ../programs/wm/gopherwin/test/test_gopher_md.c ../programs/wm/gopherwin/gopher_md.c \
                       ../programs/wm/gopherwin/gopher_icons.c ../programs/wm/gopherwin/gopher_art_data.c ../sdk/util/art.c ../sdk/gopher/gopher_url.c ../sdk/gopher/gopher_menu.c \
                       ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_gopher_md_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../programs/wm/gopherwin -I ../sdk/util -I ../sdk/gopher -I ../sdk/ui/view -I ../sdk/md4c

TESTS += test_gopher_icons
test_gopher_icons_SRC   = ../programs/wm/gopherwin/test/test_gopher_icons.c ../programs/wm/gopherwin/gopher_icons.c \
                          ../programs/wm/gopherwin/gopher_art_data.c ../sdk/util/art.c
test_gopher_icons_FLAGS = -I ../programs/wm/gopherwin -I ../sdk/util

TESTS += test_gopher_job
test_gopher_job_SRC   = ../programs/wm/gopherwin/test/test_gopher_job.c ../programs/wm/gopherwin/gopher_job.c \
                        ../sdk/gopher/gopher_net.c ../sdk/util/net_util.c
test_gopher_job_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/gopherwin -I ../sdk/gopher -I ../sdk/util -pthread

TESTS += test_url
test_url_SRC   = ../sdk/http/test/test_url.c ../sdk/http/url.c
test_url_FLAGS = -I ../sdk/http

TESTS += test_mime
test_mime_SRC   = ../sdk/mail/test/test_mime.c ../sdk/mail/mime.c ../sdk/util/b64.c
test_mime_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mail -I ../sdk/util

TESTS += test_imap_parse
test_imap_parse_SRC   = ../sdk/mail/test/test_imap_parse.c ../sdk/mail/imap_parse.c ../sdk/mail/mime.c ../sdk/util/b64.c
test_imap_parse_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mail -I ../sdk/util

TESTS += test_imap
test_imap_SRC   = ../sdk/mail/test/test_imap.c ../sdk/mail/imap.c ../sdk/mail/mail_conn.c ../sdk/mail/imap_parse.c \
                  ../sdk/mail/mime.c ../sdk/util/b64.c ../sdk/util/net_util.c
test_imap_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mail -I ../sdk/util -I ../sdk/http/test/include -pthread

TESTS += test_smtp
test_smtp_SRC   = ../sdk/mail/test/test_smtp.c ../sdk/mail/smtp.c ../sdk/mail/mail_conn.c ../sdk/util/b64.c ../sdk/util/net_util.c
test_smtp_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mail -I ../sdk/util -I ../sdk/http/test/include -pthread

TESTS += test_nntp
test_nntp_SRC   = ../sdk/mail/test/test_nntp.c ../sdk/mail/nntp.c ../sdk/mail/mail_conn.c ../sdk/util/net_util.c
test_nntp_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mail -I ../sdk/util -I ../sdk/http/test/include -pthread

TESTS += test_compose
test_compose_SRC   = ../sdk/mail/test/test_compose.c ../sdk/mail/compose.c ../sdk/mail/mail_conn.c ../sdk/mail/mime.c \
                     ../sdk/util/b64.c ../sdk/util/net_util.c
test_compose_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mail -I ../sdk/util -I ../sdk/http/test/include

TESTS += test_cache
test_cache_SRC   = ../programs/wm/mail/test/test_cache.c ../programs/wm/mail/cache.c
test_cache_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/mail

TESTS += test_body
test_body_SRC   = ../programs/wm/mail/test/test_body.c ../programs/wm/mail/body.c ../sdk/mail/mime.c ../sdk/util/b64.c
test_body_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/mail -I ../sdk/mail -I ../sdk/util

TESTS += test_newsrc
test_newsrc_SRC   = ../programs/wm/usenet/test/test_newsrc.c ../programs/wm/usenet/newsrc.c
test_newsrc_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/usenet

TESTS += test_grouplist
test_grouplist_SRC   = ../programs/wm/usenet/test/test_grouplist.c ../programs/wm/usenet/grouplist.c
test_grouplist_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/usenet

TESTS += test_threads
test_threads_SRC   = ../programs/wm/usenet/test/test_threads.c ../programs/wm/usenet/threads.c
test_threads_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/usenet

TESTS += test_article
test_article_SRC   = ../programs/wm/usenet/test/test_article.c ../programs/wm/usenet/article.c ../sdk/mail/mime.c ../sdk/util/b64.c
test_article_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/usenet -I ../sdk/mail -I ../sdk/util

TESTS += test_post
test_post_SRC   = ../programs/wm/usenet/test/test_post.c ../programs/wm/usenet/post.c ../programs/wm/mail/mail_reply.c \
                  ../sdk/mail/compose.c ../sdk/mail/mail_conn.c ../sdk/mail/mime.c ../sdk/util/b64.c ../sdk/util/net_util.c
test_post_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/usenet -I ../programs/wm/mail -I ../sdk/mail -I ../sdk/util -I ../sdk/http/test/include

TESTS += test_mail_conf
test_mail_conf_SRC   = ../programs/wm/mail/test/test_mail_conf.c ../programs/wm/mail/mail_conf.c
test_mail_conf_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/mail -I ../sdk/include

TESTS += test_mail_util
test_mail_util_SRC   = ../programs/wm/mail/test/test_mail_util.c ../programs/wm/mail/mail_folders.c ../programs/wm/mail/mail_date.c
test_mail_util_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/mail -I ../sdk/mail

TESTS += test_mail_reply
test_mail_reply_SRC   = ../programs/wm/mail/test/test_mail_reply.c ../programs/wm/mail/mail_reply.c ../sdk/mail/compose.c \
                        ../sdk/mail/mail_conn.c ../sdk/mail/mime.c ../sdk/util/b64.c ../sdk/util/net_util.c
test_mail_reply_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/mail -I ../sdk/mail -I ../sdk/util -I ../sdk/http/test/include

TESTS += test_mail_draft
test_mail_draft_SRC   = ../programs/wm/mail/test/test_mail_draft.c ../programs/wm/mail/mail_draft.c ../sdk/mail/mime.c ../sdk/util/b64.c
test_mail_draft_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/mail -I ../sdk/mail -I ../sdk/util

TESTS += test_http
test_http_SRC   = ../sdk/http/test/test_http.c ../sdk/http/http.c ../sdk/http/url.c
test_http_FLAGS = -I ../sdk/http

TESTS += test_ftp_parse
test_ftp_parse_SRC   = ../sdk/ftp/test/test_ftp_parse.c ../sdk/ftp/ftp_url.c ../sdk/ftp/ftp_reply.c ../sdk/ftp/ftp_list.c
test_ftp_parse_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/ftp

TESTS += test_ftp_session
test_ftp_session_SRC   = ../sdk/ftp/test/test_ftp_session.c ../sdk/ftp/ftp.c ../sdk/ftp/ftp_url.c \
                         ../sdk/ftp/ftp_reply.c ../sdk/ftp/ftp_list.c ../sdk/util/net_util.c
test_ftp_session_FLAGS = -Wno-missing-field-initializers -D_DEFAULT_SOURCE -I ../sdk/ftp -I ../sdk/util -pthread

TESTS += test_ftp_job
test_ftp_job_SRC   = ../programs/wm/ftpwin/test/test_ftp_job.c ../programs/wm/ftpwin/ftp_job.c ../sdk/ftp/ftp.c \
                     ../sdk/ftp/ftp_url.c ../sdk/ftp/ftp_reply.c ../sdk/ftp/ftp_list.c ../sdk/util/net_util.c
test_ftp_job_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/ftpwin -I ../sdk/ftp -I ../sdk/util -pthread

TESTS += test_ftp_pane
test_ftp_pane_SRC   = ../programs/wm/ftpwin/test/test_ftp_pane.c ../programs/wm/ftpwin/ftp_pane.c ../sdk/ftp/ftp_list.c \
                      ../sdk/util/fmt_util.c
test_ftp_pane_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/ftpwin -I ../sdk/ftp -I ../sdk/util

TESTS += test_ftp_queue
test_ftp_queue_SRC   = ../programs/wm/ftpwin/test/test_ftp_queue.c ../programs/wm/ftpwin/ftp_queue.c
test_ftp_queue_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/ftpwin

TESTS += test_ftp_walk
test_ftp_walk_SRC   = ../programs/wm/ftpwin/test/test_ftp_walk.c ../programs/wm/ftpwin/ftp_walk.c ../sdk/ftp/ftp_list.c
test_ftp_walk_FLAGS = -D_DEFAULT_SOURCE -I ../programs/wm/ftpwin -I ../sdk/ftp

TESTS += test_ftp_cli
test_ftp_cli_SRC   = ../programs/sh/ftp/test/test_ftp_cli.c ../programs/sh/ftp/ftp_fmt.c
test_ftp_cli_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/ftp -I ../sdk/ftp

TESTS += test_http_cookie
test_http_cookie_SRC   = ../sdk/http/test/test_http_cookie.c ../sdk/http/http_cookie.c ../sdk/http/url.c
test_http_cookie_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/http

TESTS += test_http_fetch
test_http_fetch_SRC   = ../sdk/http/test/test_http_fetch.c ../sdk/http/http_fetch.c ../sdk/http/http_client.c ../sdk/http/http.c ../sdk/http/http_pool.c ../sdk/http/http_cookie.c \
                        ../sdk/http/url.c ../sdk/util/net_util.c
test_http_fetch_LIBS  = $(B)/libz.a
test_http_fetch_FLAGS = -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../sdk/zlib/include -I ../sdk/http -I ../sdk/util -I ../sdk/http/test/include -pthread

TESTS += test_http_client
test_http_client_SRC   = ../sdk/http/test/test_http_client.c ../sdk/http/http_client.c ../sdk/http/http.c ../sdk/http/http_pool.c ../sdk/http/http_cookie.c \
                         ../sdk/http/url.c ../sdk/util/net_util.c
test_http_client_LIBS  = $(B)/libz.a
test_http_client_FLAGS = -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../sdk/zlib/include -I ../sdk/http -I ../sdk/util -I ../sdk/http/test/include -pthread

TESTS += test_fetch_args
test_fetch_args_SRC   = ../programs/sh/fetch/test/test_fetch_args.c ../programs/sh/fetch/fetch_args.c
test_fetch_args_FLAGS = -I ../programs/sh/fetch

TESTS += test_edit
test_edit_SRC   = ../programs/sh/sh/test/test_edit.c ../programs/sh/sh/sh_edit.c ../programs/sh/sh/sh_complete.c
test_edit_FLAGS = -D_DEFAULT_SOURCE -I ../programs/sh/sh

TESTS += test_loader_stack
test_loader_stack_SRC   = loader/test/test_loader_stack.c loader/loader_stack.c
test_loader_stack_FLAGS = -I loader

TESTS += test_loader_needed
test_loader_needed_SRC   = loader/test/test_loader_needed.c loader/loader_needed.c
test_loader_needed_FLAGS = -I loader

TESTS += test_config_parse
test_config_parse_SRC   = config/test/test_config_parse.c config/config_parse.c
test_config_parse_FLAGS = -I . -I config

TESTS += test_net_policy
test_net_policy_SRC   = net/test/test_net_policy.c net/net_policy.c
test_net_policy_FLAGS = -I net

TESTS += test_net_addrinfo
test_net_addrinfo_SRC   = net/test/test_net_addrinfo.c net/net_addrinfo.c
test_net_addrinfo_FLAGS = -I net

TESTS += test_net_tls_err
test_net_tls_err_SRC   = net/test/test_net_tls_err.c net/net_tls_err.c
test_net_tls_err_FLAGS = -I net

WM_INC = -I ../programs/wm/wm -I ../sdk/wm -I ../sdk/fortuna_client

TESTS += test_wm_proto
test_wm_proto_SRC   = ../sdk/wm/test/test_wm_proto.c ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c
test_wm_proto_FLAGS = -std=c2x -I ../sdk/wm -I ../sdk/fortuna_client

TESTS += test_service_proto
test_service_proto_SRC   = ../sdk/service/test/test_service_proto.c ../sdk/service/service_proto.c
test_service_proto_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../sdk/service

# init's services (programs/init/init_service.c) with fakes for the process
# work and the configuration; <ace/config.h> is the SDK's.
TESTS += test_init_service
test_init_service_SRC   = ../programs/init/test/test_init_service.c ../programs/init/init_service.c \
                          ../sdk/service/service_proto.c
test_init_service_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../programs/init -I ../sdk/service -I ../sdk/include

TESTS += test_wm_parts
test_wm_parts_SRC   = ../programs/wm/wm/test/test_wm_parts.c ../programs/wm/wm/wm_alloc.c ../programs/wm/wm/wm_batch.c \
                      ../programs/wm/wm/wm_route.c
test_wm_parts_FLAGS = -std=c2x $(WM_INC)

TESTS += test_wm_calendar
test_wm_calendar_SRC   = ../programs/wm/wm/test/test_wm_calendar.c ../programs/wm/wm/wm_calendar.c
test_wm_calendar_FLAGS = -std=c2x -I ../programs/wm/wm

TESTS += test_wm_volume
test_wm_volume_SRC   = ../programs/wm/wm/test/test_wm_volume.c ../programs/wm/wm/wm_volume.c
test_wm_volume_FLAGS = -std=c2x -I ../programs/wm/wm

TESTS += test_wm_monitor
test_wm_monitor_SRC   = ../programs/wm/wm/test/test_wm_monitor.c ../programs/wm/wm/wm_monitor_data.c
test_wm_monitor_FLAGS = -std=c2x -I ../programs/wm/wm -I ../sdk/include

TESTS += test_wm_pubip
test_wm_pubip_SRC   = ../programs/wm/wm/test/test_wm_pubip.c ../programs/wm/wm/wm_pubip_parse.c
test_wm_pubip_FLAGS = -std=c2x -I ../programs/wm/wm

TESTS += test_wm_menu
test_wm_menu_SRC   = ../programs/wm/wm/test/test_wm_menu.c ../programs/wm/wm/wm_menu.c ../programs/wm/wm/wm_desks.c \
                     ../programs/wm/wm/wm_theme.c ../programs/wm/wm/wm_art_data.c ../sdk/wm/wm_proto.c
test_wm_menu_FLAGS = -std=c2x $(WM_INC) -I ../sdk/util

TESTS += test_wm_dialog
test_wm_dialog_SRC   = ../programs/wm/wm/test/test_wm_dialog.c ../programs/wm/wm/wm_dialog_size.c \
                       ../programs/wm/wm/wm_art_data.c ../sdk/util/art.c
test_wm_dialog_FLAGS = -std=c2x -I ../programs/wm/wm -I ../sdk/util

TESTS += test_wm_start
test_wm_start_SRC   = ../programs/wm/wm/test/test_wm_start.c ../programs/wm/wm/wm_startmenu.c ../programs/wm/wm/wm_status.c \
                      ../programs/wm/wm/wm_menu.c ../programs/wm/wm/wm_desks.c ../sdk/wm/wm_proto.c
test_wm_start_FLAGS = -std=c2x $(WM_INC) -I ../sdk/include

TESTS += test_ide
test_ide_SRC   = ../programs/wm/ide/test/test_ide.c ../programs/wm/ide/ide_recent.c ../programs/wm/ide/ide_conf.c \
                 ../programs/wm/ide/ide_kind.c ../programs/wm/ide/ide_errscan.c ../programs/wm/ide/ide_util.c ../programs/wm/ide/ide_seq.c ../programs/wm/ide/ide_defs.c ../programs/wm/ide/ide_defscan.c ../sdk/util/path_util.c ../kernel/lib/path.c
test_ide_FLAGS = -I ../programs/wm/ide -I ../sdk/util -I ../kernel -idirafter ../sdk/include -Dace_path_resolve=path_resolve

TESTS += test_game
test_game_SRC   = ../sdk/game/test/test_game.c ../sdk/game/test/fake_backend.c \
                  $(filter-out %/game_backend_wm.c %/game_time.c %/game_audio_ace.c,$(wildcard ../sdk/game/game_*.c)) ../sdk/game/test/fake_audio.c ../sdk/fortuna_client/fortuna_client.c ../sdk/audiofile/audiofile.c ../sdk/wav/wav.c ../sdk/mp3/mp3.c ../sdk/mod/mod.c $(XM_SRC)
test_game_FLAGS = -std=c2x -D_GNU_SOURCE -I ../sdk/game -I ../sdk/game/test -I ../sdk/wm -I ../sdk/fortuna_client -idirafter ../sdk/include -I ../sdk/audiofile -I ../sdk/wav -I ../sdk/mp3 -I ../sdk/mod $(XM_FLAGS)
test_game_LDLIBS = -lm -lpthread

TESTS += test_fc_events
test_fc_events_SRC   = ../sdk/fortuna_client/test/test_fc_events.c ../sdk/fortuna_client/fortuna_client.c
test_fc_events_FLAGS = -std=c2x -I ../sdk/fortuna_client

TESTS += test_gmix
test_gmix_SRC   = ../sdk/game/test/test_gmix.c ../sdk/game/game_mix.c
test_gmix_FLAGS = -std=c2x -I ../sdk/game

TESTS += test_mml
test_mml_SRC   = ../sdk/game/test/test_mml.c ../sdk/game/game_mml.c
test_mml_FLAGS = -std=c2x -I ../sdk/game -idirafter ../sdk/include
test_mml_LDLIBS = -lm

TESTS += test_game_audio
test_game_audio_SRC   = ../sdk/game/test/test_game_audio.c ../sdk/game/test/fake_backend.c ../sdk/game/test/fake_audio.c \
                        $(filter-out %/game_backend_wm.c %/game_time.c %/game_audio_ace.c,$(wildcard ../sdk/game/game_*.c)) ../sdk/fortuna_client/fortuna_client.c ../sdk/audiofile/audiofile.c ../sdk/wav/wav.c ../sdk/mp3/mp3.c ../sdk/mod/mod.c $(XM_SRC)
test_game_audio_FLAGS = -std=c2x -D_GNU_SOURCE -I ../sdk/game -I ../sdk/game/test -I ../sdk/wm -I ../sdk/fortuna_client -idirafter ../sdk/include -I ../sdk/audiofile -I ../sdk/wav -I ../sdk/mp3 -I ../sdk/mod $(XM_FLAGS)
test_game_audio_LDLIBS = -lm -lpthread

TESTS += test_lgame
test_lgame_SRC   = ../programs/lualib/game.so/test/test_lgame.c $(wildcard ../programs/lualib/game.so/lgame*.c) ../sdk/game/test/fake_backend.c \
                   $(filter-out %/game_backend_wm.c %/game_time.c %/game_audio_ace.c,$(wildcard ../sdk/game/game_*.c)) ../sdk/game/test/fake_audio.c ../sdk/fortuna_client/fortuna_client.c ../sdk/audiofile/audiofile.c ../sdk/wav/wav.c ../sdk/mp3/mp3.c ../sdk/mod/mod.c $(XM_SRC)
test_lgame_FLAGS = -std=gnu2x -D_GNU_SOURCE -I ../programs/lualib/game.so -I ../sdk/lua -I ../sdk/game -I ../sdk/game/test -I ../sdk/wm -I ../sdk/fortuna_client -idirafter ../sdk/include -I ../sdk/audiofile -I ../sdk/wav -I ../sdk/mp3 -I ../sdk/mod $(XM_FLAGS)
test_lgame_LIBS  = $(B)/liblua.a
test_lgame_LDLIBS = -lm -ldl -lpthread
test_lgame_ARGS  = $(wildcard ../programs/lualib/game.so/test/*.lua)
test_lgame_DEPS  = $(test_lgame_ARGS)

TESTS += test_i2cgui
test_i2cgui_SRC   = ../programs/wm/i2cgui/test/test_i2cgui.c ../programs/wm/i2cgui/i2cgui_text.c
test_i2cgui_FLAGS = -std=c2x -I ../programs/wm/i2cgui

TESTS += test_wificonf
test_wificonf_SRC   = ../programs/wm/wificonf/test/test_wificonf.c ../programs/wm/wificonf/wificonf_text.c
test_wificonf_FLAGS = -std=c2x -I ../programs/wm/wificonf -I ../sdk/include

TESTS += test_calc_std
test_calc_std_SRC    = ../programs/wm/calc/test/test_calc_std.c ../programs/wm/calc/calc_std.c
test_calc_std_FLAGS  = -std=c2x -I ../programs/wm/calc
test_calc_std_LDLIBS = -lm

TESTS += test_games_common
test_games_common_SRC   = ../programs/games/common/test/test_common.c ../programs/games/common/pixmap.c \
                          ../programs/games/common/scores.c ../programs/games/common/sound.c
test_games_common_FLAGS = -std=gnu2x -I ../sdk/game -idirafter ../sdk/include

TESTS += test_snake
test_snake_SRC   = ../programs/games/snake/test/test_snake.c ../programs/games/snake/snake_rules.c
test_snake_FLAGS = -std=c2x

TESTS += test_chip8
test_chip8_SRC   = ../programs/wm/chip8/test/test_chip8.c ../programs/wm/chip8/chip8_cpu.c
test_chip8_FLAGS = -std=c2x -I ../programs/wm/chip8
test_chip8_ARGS  = ../programs/chip8 ../programs/wm/chip8/test/snap
test_chip8_DEPS  = $(wildcard ../programs/chip8/tests/*.ch8 ../programs/wm/chip8/test/snap/*.txt)

TESTS += test_chip8_screen
test_chip8_screen_SRC   = ../programs/wm/chip8/test/test_chip8_screen.c ../programs/wm/chip8/chip8_screen.c ../programs/wm/chip8/chip8_keys.c
test_chip8_screen_FLAGS = -std=c2x -I ../programs/wm/chip8

TESTS += test_chip8_index
test_chip8_index_SRC   = ../programs/wm/chip8/test/test_chip8_index.c ../programs/wm/chip8/chip8_index.c
test_chip8_index_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../programs/wm/chip8

TESTS += test_starfield
test_starfield_SRC   = ../programs/scrsavers/starfield/test/test_starfield.c ../programs/scrsavers/starfield/starfield_sky.c
test_starfield_FLAGS = -std=c2x

TESTS += test_starbench
test_starbench_SRC   = ../programs/tests/starbench/test/test_starbench.c ../programs/tests/starbench/starbench_stats.c
test_starbench_FLAGS = -std=gnu2x

TESTS += test_drop
test_drop_SRC   = ../programs/games/drop/test/test_drop.c ../programs/games/drop/drop_rules.c
test_drop_FLAGS = -std=c2x

TESTS += test_lander
test_lander_SRC    = ../programs/games/lander/test/test_lander.c ../programs/games/lander/lander_rules.c
test_lander_FLAGS  = -std=c2x
test_lander_LDLIBS = -lm

TESTS += test_klondike
test_klondike_SRC   = ../programs/games/solitaire/test/test_klondike.c
test_klondike_FLAGS = -std=c2x

TESTS += test_sol_layout
test_sol_layout_SRC   = ../programs/games/solitaire/test/test_layout.c ../programs/games/solitaire/sol_layout.c
test_sol_layout_FLAGS = -std=c2x

TESTS += test_swarm
test_swarm_SRC   = ../programs/games/swarm/test/test_swarm.c ../programs/games/swarm/swarm_rules.c
test_swarm_FLAGS = -std=c2x

TESTS += test_synth_keys
test_synth_keys_SRC   = ../programs/wm/synth/test/test_synth_keys.c ../programs/wm/synth/synth_keys.c
test_synth_keys_FLAGS = -std=c2x -I ../programs/wm/synth
test_synth_keys_LDLIBS = -lm

TESTS += test_calc_prog
test_calc_prog_SRC   = ../programs/wm/calc/test/test_calc_prog.c ../programs/wm/calc/calc_prog.c
test_calc_prog_FLAGS = -std=c2x -I ../programs/wm/calc

TESTS += test_settings
test_settings_SRC   = ../programs/wm/settings/test/test_settings.c ../programs/wm/settings/settings_model.c \
                      ../programs/wm/settings/settings_theme.c ../programs/wm/settings/settings_text.c ../sdk/service/service_proto.c ../sdk/util/size_util.c
test_settings_FLAGS = -std=c2x -D_POSIX_C_SOURCE=200809L -I ../programs/wm/settings -I ../sdk/include -I ../sdk/service -I ../sdk/util
test_settings_DEPS  = ../programs/etc/system.conf $(wildcard ../programs/etc/themes/*.conf)

TESTS += test_wm_states
test_wm_states_SRC   = ../programs/wm/wm/test/test_wm_states.c ../programs/wm/wm/wm_states.c
test_wm_states_FLAGS = -std=c2x $(WM_INC)

TESTS += test_wm_aspect
test_wm_aspect_SRC   = ../programs/wm/wm/test/test_wm_aspect.c ../programs/wm/wm/wm_aspect.c
test_wm_aspect_FLAGS = -std=c2x $(WM_INC)

TESTS += test_wm_desks
test_wm_desks_SRC   = ../programs/wm/wm/test/test_wm_desks.c ../programs/wm/wm/wm_desks.c
test_wm_desks_FLAGS = -std=c2x $(WM_INC)

TESTS += test_wm_clip
test_wm_clip_SRC   = ../programs/wm/wm/test/test_wm_clip.c ../programs/wm/wm/wm_clip.c
test_wm_clip_FLAGS = -std=c2x $(WM_INC) -I ../sdk/include

TESTS += test_wm_shot
test_wm_shot_SRC   = ../programs/wm/wm/test/test_wm_shot.c ../programs/wm/wm/wm_shot.c
test_wm_shot_FLAGS = -std=c2x $(WM_INC)

TESTS += test_wm_lend
test_wm_lend_SRC   = ../programs/wm/wm/test/test_wm_lend.c ../programs/wm/wm/wm_lend.c
test_wm_lend_FLAGS = -std=c2x $(WM_INC)

TESTS += test_wm_saver
test_wm_saver_SRC   = ../programs/wm/wm/test/test_wm_saver.c ../programs/wm/wm/wm_saver.c
test_wm_saver_FLAGS = -std=c2x $(WM_INC)

# The code editor's parts (sdk/ui/code/), without a backend.
CODE_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/code $(UI_INC)
CODE_SYN   = ../sdk/ui/code/code_syntax.c ../sdk/ui/code/code_lang_lua.c ../sdk/ui/code/code_lang_teal.c ../sdk/ui/code/code_lang_c.c \
             ../sdk/ui/code/code_lang_md.c ../sdk/ui/code/code_buf.c ../sdk/ui/ui_utf8.c

TESTS += test_code_buf
test_code_buf_SRC   = ../sdk/ui/test/test_code_buf.c ../sdk/ui/code/code_buf.c ../sdk/ui/ui_utf8.c
test_code_buf_FLAGS = $(CODE_FLAGS)

TESTS += test_code_syntax
test_code_syntax_SRC   = ../sdk/ui/test/test_code_syntax.c $(CODE_SYN)
test_code_syntax_FLAGS = $(CODE_FLAGS)

TESTS += test_code_fold
test_code_fold_SRC   = ../sdk/ui/test/test_code_fold.c ../sdk/ui/code/code_fold.c ../sdk/ui/code/code_regions.c $(CODE_SYN)
test_code_fold_FLAGS = $(CODE_FLAGS)

TESTS += test_code_vi
test_code_vi_SRC   = ../sdk/ui/test/test_code_vi.c ../sdk/ui/code/code_vi.c ../sdk/ui/code/code_vi_motion.c \
                     ../sdk/ui/code/code_vi_textobj.c ../sdk/ui/code/code_vi_search.c ../sdk/regex/ace_regex.c \
                     ../sdk/ui/code/code_buf.c ../sdk/ui/ui_utf8.c
test_code_vi_FLAGS = $(CODE_FLAGS)

# The widget tests: the test's own source, the shared libui.a and fake_backend.o.
UI_TESTS = test_ui test_ui_widgets test_ui_field test_ui_scroll test_ui_list test_ui_dropdown test_ui_context \
           test_ui_group test_ui_rows test_ui_area test_ui_hex test_ui_dialog test_ui_msgbox test_ui_fontdlg \
           test_ui_filedlg test_ui_color test_ui_clip test_ui_tree_store test_ui_tree test_ui_drag test_ui_tabs \
           test_ui_split test_ui_undo test_ui_finddlg test_ui_slider test_ui_doc test_ui_font test_ui_theme
TESTS += $(UI_TESTS)
TESTS += test_term_settings_ui
test_term_settings_ui_SRC     = ../programs/wm/term/test/test_term_settings_ui.c ../programs/wm/term/term_settings_ui.c ../programs/wm/term/term_settings.c
test_term_settings_ui_FLAGS   = -std=c2x -D_DEFAULT_SOURCE $(UI_INC) -I ../programs/wm/term
test_term_settings_ui_LIBS    = $(UI_LIBS)
test_term_settings_ui_LDFLAGS = $(UI_LDFLAGS)
$(foreach t,$(UI_TESTS),$(eval $(t)_SRC = ../sdk/ui/test/$(t).c))
$(foreach t,$(UI_TESTS),$(eval $(t)_FLAGS = -std=c2x -D_DEFAULT_SOURCE $(UI_INC)))
$(foreach t,$(UI_TESTS),$(eval $(t)_LIBS = $(UI_LIBS)))
$(foreach t,$(UI_TESTS),$(eval $(t)_LDFLAGS = $(UI_LDFLAGS)))

TESTS += test_ui_bookmarks
test_ui_bookmarks_SRC     = ../sdk/ui/test/test_ui_bookmarks.c ../sdk/ui/bm/ui_bookmarks.c ../sdk/util/bookmarks.c
test_ui_bookmarks_FLAGS   = -std=c2x -D_DEFAULT_SOURCE $(UI_INC) -I ../sdk/ui/bm -I ../sdk/util -Wno-missing-field-initializers
test_ui_bookmarks_LIBS    = $(UI_LIBS)
test_ui_bookmarks_LDFLAGS = $(UI_LDFLAGS)

TESTS += test_ui_code
test_ui_code_SRC     = ../sdk/ui/test/test_ui_code.c $(wildcard ../sdk/ui/code/*.c) ../sdk/regex/ace_regex.c
test_ui_code_FLAGS   = $(CODE_FLAGS)
test_ui_code_LIBS    = $(UI_LIBS)
test_ui_code_LDFLAGS = $(UI_LDFLAGS)

TESTS += test_lui
test_lui_SRC     = ../programs/lualib/ui.so/test/test_lui.c $(wildcard ../programs/lualib/ui.so/lui*.c)
test_lui_FLAGS   = -std=gnu2x -D_DEFAULT_SOURCE -I ../programs/lualib/ui.so -I ../sdk/lua $(UI_INC)
test_lui_LIBS    = $(UI_LIBS) $(B)/liblua.a
test_lui_LDFLAGS = $(UI_LDFLAGS)
test_lui_LDLIBS  = -lm -ldl
test_lui_ARGS    = $(wildcard ../programs/lualib/ui.so/test/*.lua)
test_lui_DEPS    = $(test_lui_ARGS)

TESTS += test_vterm
test_vterm_SRC   = ../sdk/vterm/test/test_vterm.c
test_vterm_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/vterm/include
test_vterm_LIBS  = $(B)/libvterm.a

TESTS += test_play
test_play_SRC   = ../programs/sh/play/test/test_play.c ../programs/sh/play/play_core.c
test_play_FLAGS = -I ../programs/sh/play -I ../sdk/audiofile

TESTS += test_player
test_player_SRC   = ../programs/wm/player/test/test_player.c ../programs/wm/player/player_core.c
test_player_FLAGS = -std=c2x -I ../programs/wm/player

TESTS += test_player_fft
test_player_fft_SRC   = ../programs/wm/player/test/test_player_fft.c ../programs/wm/player/player_fft.c
test_player_fft_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../programs/wm/player
test_player_fft_LDLIBS = -lm

TESTS += test_zscreen_text
test_zscreen_text_SRC   = ../programs/wm/frotz/test/test_zscreen_text.c ../programs/wm/frotz/zscreen_text.c
test_zscreen_text_FLAGS = -std=c2x -I ../programs/wm/frotz

TESTS += test_zmap
test_zmap_SRC   = ../programs/wm/frotz/test/test_zmap.c ../programs/wm/frotz/zmap.c ../programs/wm/frotz/zscreen_text.c
test_zmap_FLAGS = -std=c2x -I ../programs/wm/frotz

TESTS += test_zcode_index
test_zcode_index_SRC   = ../programs/wm/frotz/test/test_zcode_index.c ../programs/wm/frotz/zcode_index.c ../programs/wm/frotz/zpick.c
test_zcode_index_FLAGS = -std=c2x -D_DEFAULT_SOURCE -I ../programs/wm/frotz

TESTS += test_net_util
test_net_util_SRC   = ../sdk/util/test/test_net_util.c ../sdk/util/net_util.c
test_net_util_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/util

TESTS += test_path_util
test_path_util_SRC   = ../sdk/util/test/test_path_util.c ../sdk/util/path_util.c
test_path_util_FLAGS = -I ../sdk/util

TESTS += test_art
test_art_SRC   = ../sdk/util/test/test_art.c ../sdk/util/art.c
test_art_FLAGS = -std=c2x -I ../sdk/util

TESTS += test_open_util
test_open_util_SRC   = ../sdk/util/test/test_open_util.c ../sdk/util/open_util.c
test_open_util_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/util -I ../sdk/ui

TESTS += test_bookmarks
test_bookmarks_SRC   = ../sdk/util/test/test_bookmarks.c ../sdk/util/bookmarks.c
test_bookmarks_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/util

TESTS += test_size_util
test_size_util_SRC   = ../sdk/util/test/test_size_util.c ../sdk/util/size_util.c
test_size_util_FLAGS = -I ../sdk/util

TESTS += test_file_util
test_file_util_SRC   = ../sdk/util/test/test_file_util.c ../sdk/util/file_util.c
test_file_util_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/util

TESTS += test_wav
test_wav_SRC   = ../sdk/wav/test/test_wav.c ../sdk/wav/wav.c
test_wav_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/wav

TESTS += test_image
test_image_SRC   = ../sdk/image/test/test_image.c ../sdk/image/image.c ../sdk/image/image_scale.c ../sdk/image/image_quant.c ../sdk/image/image_fvb.c ../sdk/image/image_jpeg.c ../sdk/image/image_png.c ../sdk/jpegdec/jpegdec.c ../sdk/spng/spng_ace.c ../sdk/stb/stb_image.c
test_image_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/image -I ../sdk/stb -I ../sdk/jpegdec -I ../sdk/spng -I ../sdk/zlib/include -DFIX_DIR=\"../programs/tests\"
test_image_LIBS  = $(B)/libz.a
test_image_LDLIBS = -lm

TESTS += test_mp3
test_mp3_SRC   = ../sdk/mp3/test/test_mp3.c ../sdk/mp3/mp3.c
test_mp3_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mp3 -I ../sdk/mod -DFIX_DIR=\"../sdk/mp3/test\" -DMOD_DIR=\"../sdk/mod/test\"

TESTS += test_mod
test_mod_SRC   = ../sdk/mod/test/test_mod.c ../sdk/mod/mod.c
test_mod_FLAGS = -D_DEFAULT_SOURCE -I ../sdk/mod -DFIX_DIR=\"../sdk/mod/test\"

TESTS += test_xmfile
test_xmfile_SRC   = ../sdk/xm/test/test_xmfile.c ../sdk/xm/xmfile.c ../sdk/xm/libxm_xm.c ../sdk/xm/libxm_load.c ../sdk/xm/libxm_play.c
test_xmfile_FLAGS = -std=gnu23 -Wno-error -D_DEFAULT_SOURCE -I ../sdk/xm -I ../sdk/xm/compat -DFIX_DIR=\"../sdk/xm/test\"
test_xmfile_LDLIBS  = -lm

TESTS += test_audiofile
test_audiofile_SRC   = ../sdk/audiofile/test/test_audiofile.c ../sdk/audiofile/audiofile.c ../sdk/wav/wav.c ../sdk/mp3/mp3.c ../sdk/mod/mod.c ../sdk/xm/xmfile.c ../sdk/xm/libxm_xm.c ../sdk/xm/libxm_load.c ../sdk/xm/libxm_play.c
test_audiofile_FLAGS = -std=gnu23 -Wno-error -D_DEFAULT_SOURCE -I ../sdk/audiofile -I ../sdk/wav -I ../sdk/mp3 -I ../sdk/mod -I ../sdk/xm -I ../sdk/xm/compat -DFIX_DIR=\"../sdk/mp3/test\" -DMOD_DIR=\"../sdk/mod/test\" -DXM_DIR=\"../sdk/xm/test\"
test_audiofile_LDLIBS  = -lm

TESTS += test_zlib
test_zlib_SRC   = ../sdk/zlib/test/test_zlib.c
test_zlib_FLAGS = -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../sdk/zlib/include
test_zlib_LIBS  = $(B)/libz.a

TESTS += test_ui_term
test_ui_term_SRC     = ../sdk/ui/test/test_ui_term.c $(wildcard ../sdk/ui/term/*.c)
test_ui_term_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/term $(UI_INC) -I ../sdk/vterm/include
test_ui_term_LIBS    = $(UI_LIBS) $(B)/libvterm.a
test_ui_term_LDFLAGS = $(UI_LDFLAGS)

# The markdown tests run under UBSan, so test_ui_view compiles its own widget
# objects with it instead of linking libui.a.
TESTS += test_ui_view
test_ui_view_SRC     = ../sdk/ui/test/test_ui_view.c ../sdk/ui/test/fake_backend.c $(UI_HOST_SRC) \
                     $(filter-out %/view_themedlg.c %/view_themeedit.c,$(wildcard ../sdk/ui/view/*.c)) ../sdk/md4c/md4c.c ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c \
                     ../sdk/image/image.c ../sdk/image/image_scale.c ../sdk/image/image_quant.c ../sdk/image/image_fvb.c ../sdk/image/image_jpeg.c ../sdk/image/image_png.c ../sdk/jpegdec/jpegdec.c ../sdk/spng/spng_ace.c ../sdk/stb/stb_image.c ../kernel/lib/path.c
test_ui_view_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui -I ../sdk/ui/view $(UI_INC) -I ../sdk/md4c \
                     -I ../sdk/image -I ../sdk/stb -I ../sdk/jpegdec -I ../sdk/spng -I ../sdk/zlib/include -idirafter ../sdk/include -Dace_path_resolve=path_resolve -I ../kernel -DFIX_DIR=\"../programs/tests\"
test_ui_view_LDFLAGS = -fsanitize=undefined $(UI_LDFLAGS)
test_ui_view_LIBS    = $(B)/libz.a
test_ui_view_LDLIBS  = -lm

# The text theme dialog sits in the view library: same sources as test_ui_view.
TESTS += test_ui_themedlg
test_ui_themedlg_SRC     = ../sdk/ui/test/test_ui_themedlg.c $(filter-out ../sdk/ui/test/test_ui_view.c,$(test_ui_view_SRC)) ../sdk/ui/view/view_themedlg.c ../sdk/ui/view/view_themeedit.c ../sdk/ui/ui_texttheme.c
test_ui_themedlg_FLAGS   = $(test_ui_view_FLAGS)
test_ui_themedlg_LDFLAGS = $(test_ui_view_LDFLAGS)
test_ui_themedlg_LIBS    = $(test_ui_view_LIBS)
test_ui_themedlg_LDLIBS  = $(test_ui_view_LDLIBS)

TESTS += test_ui_view_doc
test_ui_view_doc_SRC     = ../sdk/ui/test/test_ui_view_doc.c ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_ui_view_doc_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/view -I ../sdk/md4c
test_ui_view_doc_LDFLAGS = -fsanitize=undefined

TESTS += test_ui_html_doc
test_ui_html_doc_SRC     = ../sdk/ui/test/test_ui_html_doc.c ../sdk/ui/view/view_html.c ../sdk/ui/view/html_tok.c ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_ui_html_doc_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/view -I ../sdk/md4c
test_ui_html_doc_LDFLAGS = -fsanitize=undefined

TESTS += test_ui_html_tok
test_ui_html_tok_SRC     = ../sdk/ui/test/test_ui_html_tok.c ../sdk/ui/view/html_tok.c
test_ui_html_tok_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/view
test_ui_html_tok_LDFLAGS = -fsanitize=undefined

TESTS += test_ui_view_layout
test_ui_view_layout_SRC     = ../sdk/ui/test/test_ui_view_layout.c ../sdk/ui/view/view_layout.c ../sdk/ui/view/view_html.c ../sdk/ui/view/html_tok.c ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_ui_view_layout_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/view -I ../sdk/md4c
test_ui_view_layout_LDFLAGS = -fsanitize=undefined

TESTS += test_ui_view_theme
test_ui_view_theme_SRC     = ../sdk/ui/test/test_ui_view_theme.c ../sdk/ui/view/view_theme.c ../sdk/ui/view/view_layout.c ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_ui_view_theme_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/view -I ../sdk/md4c
test_ui_view_theme_LDFLAGS = -fsanitize=undefined

TESTS += test_ui_view_select
test_ui_view_select_SRC     = ../sdk/ui/test/test_ui_view_select.c ../sdk/ui/view/view_select.c ../sdk/ui/view/view_layout.c ../sdk/ui/view/view_markdown.c ../sdk/md4c/md4c.c
test_ui_view_select_FLAGS   = -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/view -I ../sdk/md4c
test_ui_view_select_LDFLAGS = -fsanitize=undefined

# --- Checks that are not a compiled test ------------------------------------

CHECKS = mkrom screenshot art luamanual vtdump examples-selftest doclinks sdk

# mkrom.py refuses a duplicate name, a missing source and an image over --max-size.
$(B)/mkrom.ok: tools/mkrom.py tools/test_mkrom.py fs/test/rom_fixture/manifest.txt $(wildcard fs/test/rom_fixture/*)
	@set -e; m=$(B)/mkrom_dup.txt; \
	{ cat fs/test/rom_fixture/manifest.txt; echo "empty	fs/test/rom_fixture/empty"; } > $$m; \
	if python3 -B tools/mkrom.py --api 5 --built x $$m $(B)/mkrom_x.img 2> $(B)/mkrom.log; then \
	    echo "FAIL mkrom: duplicate accepted"; exit 1; fi; \
	if python3 -B tools/mkrom.py --api 5 --built x --max-size 100 fs/test/rom_fixture/manifest.txt $(B)/mkrom_x.img 2>> $(B)/mkrom.log; then \
	    echo "FAIL mkrom: --max-size ignored"; exit 1; fi; \
	printf 'a\tnope\n' > $$m; \
	if python3 -B tools/mkrom.py --api 5 --built x $$m $(B)/mkrom_x.img 2>> $(B)/mkrom.log; then \
	    echo "FAIL mkrom: missing source accepted"; exit 1; fi; \
	printf 'a\tfs/test/rom_fixture/hello.txt\tx\n' > $$m; \
	if python3 -B tools/mkrom.py --api 5 --built x $$m $(B)/mkrom_x.img 2>> $(B)/mkrom.log; then \
	    echo "FAIL mkrom: third column x accepted"; exit 1; fi; \
	python3 -B tools/mkrom.py --api 5 --built x fs/test/rom_fixture/manifest.txt $(B)/mkrom_x.img; \
	python3 -B tools/test_mkrom.py $(B)/mkrom_x.img > /dev/null; \
	grep -q duplicate $(B)/mkrom.log && grep -q "over the limit" $(B)/mkrom.log && grep -q "third column" $(B)/mkrom.log; \
	echo "PASS mkrom"; touch $@

$(B)/screenshot.ok: tools/test_screenshot.py tools/screenshot.py
	@if python3 -B tools/test_screenshot.py > $(B)/screenshot.log 2>&1; then echo "PASS screenshot"; touch $@; \
	else echo "FAIL screenshot"; cat $(B)/screenshot.log; rm -f $@; exit 1; fi

# art.py: the UI art sheet's importer (and the committed sheet against the committed C files).
$(B)/art.ok: tools/test_art.py tools/art.py ../art/ui/sheet.png ../art/ui/sheet.txt $(wildcard ../sdk/ui/*_art_data.[ch] ../programs/wm/*/*_art_data.[ch])
	@if python3 -B tools/test_art.py > $(B)/art.log 2>&1; then echo "PASS art"; touch $@; \
	else echo "FAIL art"; cat $(B)/art.log; rm -f $@; exit 1; fi

# lua-manual.py: conversion rules, and the committed pages' links and slugs.
$(B)/luamanual.ok: tools/test_lua_manual.py tools/lua-manual.py $(wildcard ../doc/developer/lua/manual/*.md)
	@if python3 -B tools/test_lua_manual.py > $(B)/luamanual.log 2>&1; then echo "PASS luamanual"; touch $@; \
	else echo "FAIL luamanual"; cat $(B)/luamanual.log; rm -f $@; exit 1; fi

# vtdump is a program for the board; here it is only syntax-checked.
$(B)/vtdump.ok: ../programs/tests/vtdump/vtdump.c $(wildcard ../sdk/vterm/include/*.h)
	@if cc $(HOST_CFLAGS) -std=gnu11 -I ../sdk/vterm/include -I ../sdk/include -fsyntax-only $< > $(B)/vtdump.log 2>&1; \
	then echo "PASS vtdump (syntax)"; touch $@; \
	else echo "FAIL vtdump"; cat $(B)/vtdump.log; rm -f $@; exit 1; fi

$(B)/examples-selftest.ok: ../test/examples/check.py
	@if python3 ../test/examples/check.py --self-test --build $(abspath $(B))/examples-selftest > $(B)/examples-selftest.log 2>&1; \
	then echo "PASS examples-selftest"; touch $@; \
	else echo "FAIL examples-selftest"; cat $(B)/examples-selftest.log; rm -f $@; exit 1; fi

$(B)/doclinks.ok: tools/doc-links.py
	@if python3 -B tools/doc-links.py --self-test > $(B)/doclinks.log 2>&1; \
	then echo "PASS doclinks"; touch $@; \
	else echo "FAIL doclinks"; cat $(B)/doclinks.log; rm -f $@; exit 1; fi

# test-sdk (kernel/Makefile) builds sdk/example both ways; it reruns when what it
# builds changes. Without the toolchain it prints its skip line and writes no stamp.
SDK_DEPS = $(shell find ../sdk/example ../sdk/include -type f) ../sdk/ace.mk ../sdk/ace-program.cmake \
           ../sdk/symbols.txt $(wildcard ../sdk/lua/*.h) \
           $(addprefix ../programs/sh/lua/,lua.h luaconf.h lauxlib.h lualib.h)
$(B)/sdk.ok: $(SDK_DEPS)
	@if command -v xtensa-esp32s3-elf-gcc >/dev/null; then $(MAKE) --no-print-directory test-sdk && touch $@; \
	else $(MAKE) --no-print-directory test-sdk; fi

# --- Wiring -----------------------------------------------------------------

$(foreach l,$(LIBS),$(eval $(call LIB_RULE,$(l))))
$(foreach t,$(TESTS),$(eval $(call TEST_RULE,$(t))))

# Object names of ../ sources start with a dot, which `*` does not match: list both, or a
# header change would leave stale objects (a test then ran on a struct of the old size).
-include $(wildcard $(B)/obj/*/*.d) $(wildcard $(B)/obj/*/.*.d)

.PHONY: test
test: $(addprefix $(B)/,$(addsuffix .ok,$(TESTS) $(CHECKS)))
