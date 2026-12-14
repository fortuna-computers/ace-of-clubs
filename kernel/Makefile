# ---------------------------------------------------------------------------
# Ace of Clubs firmware (ESP32-S3 N16R8).
#
# The real build system is ESP-IDF (CMake + Ninja, driven by idf.py); this
# Makefile is a thin wrapper so every sample on the bench is used the same way.
#
# First, once per shell:  source load-esp32.sh   (undo: source unload-esp32.sh)
#
#   make             build build/$(TARGET)/ace-of-clubs.bin
#                    (build and flash print only warnings, errors and the
#                    summary; the full log is in build/$(TARGET)/idf.log;
#                    V=1 prints everything)
#   make check       verify the Pi can talk to the chip (reads its ID, writes nothing)
#   make flash       flash over the "USB" port (native USB)
#   make serial      computer's terminal: UART0 on the "UART" port (USB-serial bridge)
#   make monitor     debug console on the "USB" port: ESP-IDF monitor, decodes
#                    crash backtraces (Ctrl-] exits)
#   make run         flash, then open the monitor
#   make menuconfig  edit the ESP-IDF configuration for $(TARGET)
#   make size        show memory usage
#   make test        run the host unit tests (no board, no ESP-IDF needed),
#                    and check the SDK's two build recipes agree (with ESP-IDF)
#   make board-test  run the board test battery over the UART (test/board/,
#                    ~3 minutes; needs pyserial and the board on the bench);
#                    BOARD_TEST_ARGS="--destructive sh" passes options through
#   make bear        write compile_commands.json (firmware + host tests) for
#                    clangd and other editor tooling
#   make netlist     print the schematic's parts and nets, one line per net
#                    (needs KiCad's kicad-cli, on PATH or as the flatpak)
#   make reset       restart the firmware
#   make erase       erase the whole flash
#   make clean       remove build/$(TARGET)
#   make distclean   remove build/ for all targets
#
# Any variable can be overridden from the command line, e.g.
#   make flash TARGET=esp32s3 PORT=/dev/ttyACM1
# Each target builds in its own directory, so switching chips needs no clean.
# ---------------------------------------------------------------------------

# --- Target ----------------------------------------------------------------
# esp32, esp32s2, esp32s3, esp32c2, esp32c3, esp32c5, esp32c6, esp32h2, esp32p4
TARGET       = esp32s3

# --- Serial ports ----------------------------------------------------------
# The DevKit has two USB ports, each found by its stable name in
# /dev/serial/by-id (not by the ttyUSB/ttyACM number):
#   PORT       the "USB" port, the chip's native USB-Serial-JTAG. Flashing,
#              reset and the debug console (ESP_LOGx, printf, panics).
#   UART_PORT  the "UART" port, a USB-serial bridge (CP210x, CH340/CH343,
#              FTDI) on UART0: the computer's own serial terminal.
# With several boards connected (e.g. a Pico), set them by hand,
# e.g. PORT=/dev/ttyACM1 UART_PORT=/dev/ttyUSB1.
PORT         = $(or $(firstword $(wildcard /dev/serial/by-id/usb-Espressif_*)),/dev/ttyACM0)
UART_GLOBS   = /dev/serial/by-id/usb-Silicon_Labs_CP210* \
               /dev/serial/by-id/usb-1a86_* \
               /dev/serial/by-id/usb-FTDI_*
UART_PORT    = $(or $(firstword $(wildcard $(UART_GLOBS))),/dev/ttyUSB0)
FLASH_BAUD   = 460800
# UART0 baud rate, set by the firmware. USB-Serial-JTAG ignores the baud rate.
BAUD         = 115200
SERIAL_TERMINAL = picocom -b $(BAUD) $(UART_PORT)

# --- ESP-IDF ---------------------------------------------------------------
# The ESP-IDF environment (idf.py, esptool, the toolchain) is loaded once per
# shell with `source load-esp32.sh`; undo it with `source unload-esp32.sh`.
# The targets that need it stop with a reminder if it is not loaded.
BUILD_DIR    = build/$(TARGET)
# The flash baud rate goes in ESPBAUD, not `-b`: idf.py would also use `-b`
# as the monitor's baud rate.
IDF          = ESPBAUD=$(FLASH_BAUD) idf.py -B $(BUILD_DIR) \
               -D IDF_TARGET=$(TARGET) -D SDKCONFIG=$(BUILD_DIR)/sdkconfig \
               -p $(PORT)

# Build and flash are quiet by default: the full idf.py output goes to
# $(IDF_LOG) and only the lines worth reading are shown. `make V=1` shows all.
# (Plain sh has no pipefail, hence the log file and the saved exit status.)
IDF_LOG      = $(BUILD_DIR)/idf.log
IDF_SHOW     = warning:|error:|Error|FAILED|binary size|Wrote |Hash of data|Hard resetting
ifeq ($(V),1)
quiet_idf    = $(IDF) $(1)
else
quiet_idf    = @mkdir -p $(BUILD_DIR); \
               $(IDF) $(1) > $(IDF_LOG) 2>&1; status=$$?; \
               grep -E '$(IDF_SHOW)' $(IDF_LOG) | tail -n 40; \
               if [ $$status -ne 0 ]; then echo "idf.py $(1) failed; full log: $(IDF_LOG)" >&2; \
               else echo "idf.py $(1) OK (full log: $(IDF_LOG))"; fi; exit $$status
endif

# ---------------------------------------------------------------------------

.DEFAULT_GOAL := all

.PHONY: idf-env all check flash serial run monitor menuconfig size test test-sdk examples-test board-test bear netlist reset erase clean distclean

idf-env:
	@command -v idf.py > /dev/null || { \
	    echo "The ESP32 environment is not loaded. Run:  source load-esp32.sh" >&2; exit 1; }

all: idf-env
	$(call quiet_idf,build)

# Talk to the chip without writing anything: esptool resets it into the
# bootloader and reads the chip type and MAC; fails if there is no answer.
check: idf-env
	esptool -p $(PORT) chip-id

flash: idf-env
	$(call quiet_idf,flash)

serial:
	$(SERIAL_TERMINAL)

run: flash monitor

monitor: idf-env
	$(IDF) monitor

menuconfig: idf-env
	$(IDF) menuconfig

size: idf-env
	$(IDF) size

# Unit tests for the pure-C parts of the kernel, built for this machine.
HOST_BUILD   = build/host
# The widget library's sources for its host tests (sdk/ui/test/).
UI_HOST_SRC  = $(filter-out %/ui_backend_wm.c,$(wildcard ../sdk/ui/ui_*.c))
HOST_CFLAGS  = -std=c11 -Wall -Wextra -Werror -g
# libvterm (sdk/vterm/, upstream unchanged) warns under -Wall -Wextra; its sources get no warnings.
VTERM_HOST_CFLAGS = -std=c99 -g -w -I ../sdk/vterm/include

# The vendored Lua as a host library, for the Lua binding's tests (without lua.c).
LUA_HOST_SRC = $(filter-out ../programs/lua/lua.c,$(wildcard ../programs/lua/*.c))
$(HOST_BUILD)/liblua.a: $(LUA_HOST_SRC)
	mkdir -p $(HOST_BUILD)/lua
	for f in $(LUA_HOST_SRC); do cc -O1 -w -std=gnu11 -DLUA_USE_LINUX -c -o $(HOST_BUILD)/lua/$$(basename $$f .c).o $$f || exit 1; done
	ar rcs $@ $(HOST_BUILD)/lua/*.o

test: $(HOST_BUILD)/liblua.a
	mkdir -p $(HOST_BUILD)
	cc $(HOST_CFLAGS) -I . -I drivers/tty -o $(HOST_BUILD)/test_tty \
	    drivers/tty/test/test_tty.c drivers/tty/tty_escape.c drivers/tty/tty_ldisc.c drivers/tty/tty_queue.c drivers/tty/tty_report.c \
	    lib/utf8.c
	$(HOST_BUILD)/test_tty
	cc $(HOST_CFLAGS) -I drivers/tty -o $(HOST_BUILD)/test_pty_ring \
	    drivers/tty/test/test_pty_ring.c drivers/tty/pty_ring.c
	$(HOST_BUILD)/test_pty_ring
	cc $(HOST_CFLAGS) -I . -I kshell -o $(HOST_BUILD)/test_kshell \
	    kshell/test/test_kshell.c kshell/kshell_line.c kshell/kshell_parse.c kshell/kshell_format.c \
	    kshell/kshell_banner.c lib/utf8.c
	$(HOST_BUILD)/test_kshell
	cc $(HOST_CFLAGS) -I . -I kshell -o $(HOST_BUILD)/test_edbuf \
	    kshell/test/test_edbuf.c kshell/kshell_edbuf.c
	$(HOST_BUILD)/test_edbuf
	cc $(HOST_CFLAGS) -I . -o $(HOST_BUILD)/test_utf8 \
	    lib/test/test_utf8.c lib/utf8.c
	$(HOST_BUILD)/test_utf8
	cc $(HOST_CFLAGS) -I . -o $(HOST_BUILD)/test_path \
	    lib/test/test_path.c lib/path.c
	$(HOST_BUILD)/test_path
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -I . -I file -o $(HOST_BUILD)/test_file \
	    file/test/test_file.c file/file.c file/file_vfs.c \
	    file/file_dir.c file/file_mem.c
	$(HOST_BUILD)/test_file
	cc $(HOST_CFLAGS) -I . -I file -o $(HOST_BUILD)/test_pipe_buf \
	    file/test/test_pipe_buf.c file/pipe_buf.c
	$(HOST_BUILD)/test_pipe_buf
	cc $(HOST_CFLAGS) -I . -I ipc -o $(HOST_BUILD)/test_mq_buf \
	    ipc/test/test_mq_buf.c ipc/mq_buf.c
	$(HOST_BUILD)/test_mq_buf
	cc $(HOST_CFLAGS) -Wno-nonnull-compare -D_POSIX_C_SOURCE=200809L -I ../programs/sbase-port -o $(HOST_BUILD)/test_compat \
	    ../programs/sbase-port/test/test_compat.c ../programs/sbase-port/ace_compat.c
	$(HOST_BUILD)/test_compat
	cc $(HOST_CFLAGS) -I . -I fs -o $(HOST_BUILD)/test_fs \
	    fs/test/test_fs.c fs/fs_mbr.c
	$(HOST_BUILD)/test_fs
	cc $(HOST_CFLAGS) -I . -I fs -o $(HOST_BUILD)/test_fs_rom \
	    fs/test/test_fs_rom.c fs/fs_rom_dir.c
	$(HOST_BUILD)/test_fs_rom
	cc $(HOST_CFLAGS) -I . -I fs -o $(HOST_BUILD)/test_fs_fds \
	    fs/test/test_fs_fds.c fs/fs_fds.c
	$(HOST_BUILD)/test_fs_fds
	cc $(HOST_CFLAGS) -I . -I drivers/ds1307 -o $(HOST_BUILD)/test_ds1307 \
	    drivers/ds1307/test/test_ds1307.c drivers/ds1307/ds1307_regs.c
	$(HOST_BUILD)/test_ds1307
	cc $(HOST_CFLAGS) -I . -I drivers/gpu -o $(HOST_BUILD)/test_gpu_flow \
	    drivers/gpu/test/test_gpu_flow.c drivers/gpu/gpu_flow.c
	$(HOST_BUILD)/test_gpu_flow
	cc $(HOST_CFLAGS) -I . -I gfx -o $(HOST_BUILD)/test_gfx_events \
	    gfx/test/test_gfx_events.c gfx/gfx_events.c
	$(HOST_BUILD)/test_gfx_events
	cc $(HOST_CFLAGS) -I . -I clock -o $(HOST_BUILD)/test_clock \
	    clock/test/test_clock.c clock/clock_parse.c
	$(HOST_BUILD)/test_clock
	cc $(HOST_CFLAGS) -I . -I proc -o $(HOST_BUILD)/test_proc_table \
	    proc/test/test_proc_table.c proc/proc_table.c proc/proc_env.c
	$(HOST_BUILD)/test_proc_table
	cc $(HOST_CFLAGS) -I . -I proc -o $(HOST_BUILD)/test_proc_fd \
	    proc/test/test_proc_fd.c proc/proc_fd.c
	$(HOST_BUILD)/test_proc_fd
	cc $(HOST_CFLAGS) -I . -I proc -o $(HOST_BUILD)/test_proc_env \
	    proc/test/test_proc_env.c proc/proc_env.c
	$(HOST_BUILD)/test_proc_env
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -I . -I proc -o $(HOST_BUILD)/test_proc_sig \
	    proc/test/test_proc_sig.c proc/proc_sig.c
	$(HOST_BUILD)/test_proc_sig
	cc $(HOST_CFLAGS) -I . -I mem -o $(HOST_BUILD)/test_mem \
	    mem/test/test_mem.c mem/mem.c
	$(HOST_BUILD)/test_mem
	cc $(HOST_CFLAGS) -I . -I loader -o $(HOST_BUILD)/test_loader_symbols \
	    loader/test/test_loader_symbols.c loader/loader_symbols.c
	$(HOST_BUILD)/test_loader_symbols
	cc $(HOST_CFLAGS) -I ../programs/sh -o $(HOST_BUILD)/test_sh \
	    ../programs/sh/test/test_sh.c ../programs/sh/sh_parse.c ../programs/sh/sh_expand.c
	$(HOST_BUILD)/test_sh
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -I ../programs/sh -o $(HOST_BUILD)/test_alias \
	    ../programs/sh/test/test_alias.c ../programs/sh/sh_alias.c
	$(HOST_BUILD)/test_alias
	cc $(HOST_CFLAGS) -I ../programs/ping -o $(HOST_BUILD)/test_ping \
	    ../programs/ping/test/test_ping.c ../programs/ping/ping_icmp.c
	$(HOST_BUILD)/test_ping
	cc $(HOST_CFLAGS) -I ../programs/mdview -o $(HOST_BUILD)/test_mdview \
	    ../programs/mdview/test/test_mdview.c ../programs/mdview/mdview_link.c
	$(HOST_BUILD)/test_mdview
	cc $(HOST_CFLAGS) -I ../programs/help -I ../sdk/md4c -DDOC_DIR=\"../doc\" -o $(HOST_BUILD)/test_help_tree \
	    ../programs/help/test/test_help_tree.c ../programs/help/help_tree.c ../sdk/md4c/md4c.c
	$(HOST_BUILD)/test_help_tree
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -I ../programs/files -o $(HOST_BUILD)/test_files \
	    ../programs/files/test/test_files.c ../programs/files/files_path.c \
	    ../programs/files/files_open.c ../programs/files/files_ops.c \
	    ../programs/files/files_clip.c
	$(HOST_BUILD)/test_files
	mkdir -p $(HOST_BUILD)/zlib
	for f in $(wildcard ../sdk/zlib/src/*.c); do \
	    cc -std=gnu11 -g -w -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../sdk/zlib/include -c -o $(HOST_BUILD)/zlib/$$(basename $$f .c).o $$f || exit 1; \
	done
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../programs/pixed -I ../sdk/zlib/include \
	    -o $(HOST_BUILD)/test_pixed \
	    ../programs/pixed/test/test_pixed.c ../programs/pixed/px_image.c ../programs/pixed/px_fvb.c \
	    ../programs/pixed/px_file.c ../programs/pixed/px_tools.c ../programs/pixed/px_undo.c \
	    ../programs/pixed/px_text.c ../programs/pixed/px_runs.c $(HOST_BUILD)/zlib/*.o
	$(HOST_BUILD)/test_pixed
	cc $(HOST_CFLAGS) -I ../programs/term -o $(HOST_BUILD)/test_term_settings \
	    ../programs/term/test/test_term_settings.c ../programs/term/term_settings.c
	$(HOST_BUILD)/test_term_settings
	cc $(HOST_CFLAGS) -I ../programs/nc -o $(HOST_BUILD)/test_nc_args \
	    ../programs/nc/test/test_nc_args.c ../programs/nc/nc_args.c
	$(HOST_BUILD)/test_nc_args
	cc $(HOST_CFLAGS) -I ../programs/telnet -o $(HOST_BUILD)/test_telnet_proto \
	    ../programs/telnet/test/test_telnet_proto.c ../programs/telnet/telnet_proto.c
	$(HOST_BUILD)/test_telnet_proto
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -I ../programs/gopher -o $(HOST_BUILD)/test_gopher \
	    ../programs/gopher/test/test_gopher.c ../programs/gopher/gopher_url.c \
	    ../programs/gopher/gopher_menu.c ../programs/gopher/gopher_hist.c
	$(HOST_BUILD)/test_gopher
	cc $(HOST_CFLAGS) -I ../programs/fetch -o $(HOST_BUILD)/test_url \
	    ../programs/fetch/test/test_url.c ../programs/fetch/url.c
	$(HOST_BUILD)/test_url
	cc $(HOST_CFLAGS) -I ../programs/fetch -o $(HOST_BUILD)/test_http \
	    ../programs/fetch/test/test_http.c ../programs/fetch/http.c ../programs/fetch/url.c
	$(HOST_BUILD)/test_http
	cc $(HOST_CFLAGS) -I ../programs/fetch -o $(HOST_BUILD)/test_fetch_args \
	    ../programs/fetch/test/test_fetch_args.c ../programs/fetch/fetch_args.c
	$(HOST_BUILD)/test_fetch_args
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -I ../programs/sh -o $(HOST_BUILD)/test_edit \
	    ../programs/sh/test/test_edit.c ../programs/sh/sh_edit.c ../programs/sh/sh_complete.c
	$(HOST_BUILD)/test_edit
	cc $(HOST_CFLAGS) -I loader -o $(HOST_BUILD)/test_loader_stack \
	    loader/test/test_loader_stack.c loader/loader_stack.c
	$(HOST_BUILD)/test_loader_stack
	cc $(HOST_CFLAGS) -I . -I config -o $(HOST_BUILD)/test_config_parse \
	    config/test/test_config_parse.c config/config_parse.c
	$(HOST_BUILD)/test_config_parse
	cc $(HOST_CFLAGS) -I net -o $(HOST_BUILD)/test_net_policy \
	    net/test/test_net_policy.c net/net_policy.c
	$(HOST_BUILD)/test_net_policy
	cc $(HOST_CFLAGS) -I net -o $(HOST_BUILD)/test_net_addrinfo \
	    net/test/test_net_addrinfo.c net/net_addrinfo.c
	$(HOST_BUILD)/test_net_addrinfo
	cc $(HOST_CFLAGS) -I net -o $(HOST_BUILD)/test_net_tls_err \
	    net/test/test_net_tls_err.c net/net_tls_err.c
	$(HOST_BUILD)/test_net_tls_err
	cc $(HOST_CFLAGS) -std=c2x -I ../sdk/wm -I ../sdk/fortuna_client -o $(HOST_BUILD)/test_wm_proto \
	    ../sdk/wm/test/test_wm_proto.c ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c
	$(HOST_BUILD)/test_wm_proto
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -I ../sdk/wm -I ../sdk/fortuna_client -o $(HOST_BUILD)/test_wm_parts \
	    ../programs/wm/test/test_wm_parts.c ../programs/wm/wm_alloc.c ../programs/wm/wm_batch.c \
	    ../programs/wm/wm_route.c
	$(HOST_BUILD)/test_wm_parts
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -o $(HOST_BUILD)/test_wm_calendar \
	    ../programs/wm/test/test_wm_calendar.c ../programs/wm/wm_calendar.c
	$(HOST_BUILD)/test_wm_calendar
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -I ../sdk/wm -I ../sdk/fortuna_client -o $(HOST_BUILD)/test_wm_menu \
	    ../programs/wm/test/test_wm_menu.c ../programs/wm/wm_menu.c ../programs/wm/wm_desks.c ../programs/wm/wm_theme.c \
	    ../sdk/wm/wm_proto.c
	$(HOST_BUILD)/test_wm_menu
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -I ../sdk/wm -I ../sdk/fortuna_client -I ../sdk/include \
	    -o $(HOST_BUILD)/test_wm_start ../programs/wm/test/test_wm_start.c ../programs/wm/wm_startmenu.c \
	    ../programs/wm/wm_status.c ../programs/wm/wm_menu.c ../programs/wm/wm_desks.c ../sdk/wm/wm_proto.c
	$(HOST_BUILD)/test_wm_start
	cc $(HOST_CFLAGS) -I ../programs/ide -o $(HOST_BUILD)/test_ide \
	    ../programs/ide/test/test_ide.c ../programs/ide/ide_project.c ../programs/ide/ide_recent.c \
	    ../programs/ide/ide_kind.c ../programs/ide/ide_errscan.c
	$(HOST_BUILD)/test_ide
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/game -I ../sdk/game/test -I ../sdk/wm -I ../sdk/fortuna_client \
	    -o $(HOST_BUILD)/test_game ../sdk/game/test/test_game.c ../sdk/game/test/fake_backend.c \
	    $(filter-out %/game_backend_wm.c,$(wildcard ../sdk/game/game_*.c)) ../sdk/fortuna_client/fortuna_client.c
	$(HOST_BUILD)/test_game
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wificonf -I ../sdk/include \
	    -o $(HOST_BUILD)/test_wificonf ../programs/wificonf/test/test_wificonf.c ../programs/wificonf/wificonf_text.c
	$(HOST_BUILD)/test_wificonf
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/calc \
	    -o $(HOST_BUILD)/test_calc_std ../programs/calc/test/test_calc_std.c ../programs/calc/calc_std.c -lm
	$(HOST_BUILD)/test_calc_std
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/calc \
	    -o $(HOST_BUILD)/test_calc_prog ../programs/calc/test/test_calc_prog.c ../programs/calc/calc_prog.c
	$(HOST_BUILD)/test_calc_prog
	cc $(HOST_CFLAGS) -std=c2x -D_POSIX_C_SOURCE=200809L -I ../programs/settings -I ../sdk/include \
	    -o $(HOST_BUILD)/test_settings ../programs/settings/test/test_settings.c \
	    ../programs/settings/settings_model.c ../programs/settings/settings_theme.c \
	    ../programs/settings/settings_text.c
	$(HOST_BUILD)/test_settings
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -I ../sdk/wm -I ../sdk/fortuna_client \
	    -o $(HOST_BUILD)/test_wm_states ../programs/wm/test/test_wm_states.c ../programs/wm/wm_states.c
	$(HOST_BUILD)/test_wm_states
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -I ../sdk/wm -I ../sdk/fortuna_client \
	    -o $(HOST_BUILD)/test_wm_desks ../programs/wm/test/test_wm_desks.c ../programs/wm/wm_desks.c
	$(HOST_BUILD)/test_wm_desks
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -I ../sdk/wm -I ../sdk/fortuna_client -I ../sdk/include \
	    -o $(HOST_BUILD)/test_wm_clip ../programs/wm/test/test_wm_clip.c ../programs/wm/wm_clip.c
	$(HOST_BUILD)/test_wm_clip
	cc $(HOST_CFLAGS) -std=c2x -I ../programs/wm -I ../sdk/wm -I ../sdk/fortuna_client \
	    -o $(HOST_BUILD)/test_wm_shot ../programs/wm/test/test_wm_shot.c ../programs/wm/wm_shot.c
	$(HOST_BUILD)/test_wm_shot
	python3 -B tools/test_screenshot.py
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/test -I ../sdk/wm -I ../sdk/fortuna_client -o $(HOST_BUILD)/test_code_buf \
	    ../sdk/ui/test/test_code_buf.c ../sdk/ui/code/code_buf.c ../sdk/ui/ui_utf8.c
	$(HOST_BUILD)/test_code_buf
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/code -I ../sdk/ui/test -I ../sdk/wm -I ../sdk/fortuna_client -o $(HOST_BUILD)/test_code_syntax \
	    ../sdk/ui/test/test_code_syntax.c ../sdk/ui/code/code_syntax.c ../sdk/ui/code/code_lang_lua.c ../sdk/ui/code/code_lang_c.c ../sdk/ui/code/code_lang_md.c ../sdk/ui/code/code_buf.c ../sdk/ui/ui_utf8.c
	$(HOST_BUILD)/test_code_syntax
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/code -I ../sdk/ui/test -I ../sdk/wm -I ../sdk/fortuna_client -o $(HOST_BUILD)/test_code_fold \
	    ../sdk/ui/test/test_code_fold.c ../sdk/ui/code/code_fold.c ../sdk/ui/code/code_regions.c ../sdk/ui/code/code_syntax.c ../sdk/ui/code/code_lang_lua.c ../sdk/ui/code/code_lang_c.c ../sdk/ui/code/code_lang_md.c ../sdk/ui/code/code_buf.c ../sdk/ui/ui_utf8.c
	$(HOST_BUILD)/test_code_fold
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/code -I ../sdk/ui/test -I ../sdk/wm -I ../sdk/fortuna_client -o $(HOST_BUILD)/test_code_vi \
	    ../sdk/ui/test/test_code_vi.c ../sdk/ui/code/code_vi.c ../sdk/ui/code/code_vi_motion.c ../sdk/ui/code/code_vi_textobj.c ../sdk/ui/code/code_vi_search.c ../sdk/regex/ace_regex.c ../sdk/ui/code/code_buf.c ../sdk/ui/ui_utf8.c
	$(HOST_BUILD)/test_code_vi
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/code -I ../sdk/ui/test -I ../sdk/wm \
	    -I ../sdk/fortuna_client -Wl,--wrap=poll -o $(HOST_BUILD)/test_ui_code \
	    ../sdk/ui/test/test_ui_code.c ../sdk/ui/test/fake_backend.c $(UI_HOST_SRC) $(wildcard ../sdk/ui/code/*.c) ../sdk/regex/ace_regex.c \
	    ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c
	$(HOST_BUILD)/test_ui_code
	for t in test_ui test_ui_widgets test_ui_field test_ui_scroll test_ui_list test_ui_dropdown test_ui_context test_ui_group test_ui_rows test_ui_area test_ui_hex test_ui_dialog test_ui_msgbox test_ui_fontdlg test_ui_filedlg test_ui_color test_ui_clip test_ui_tree_store test_ui_tree test_ui_drag test_ui_tabs test_ui_split; do \
	    cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/test -I ../sdk/wm -I ../sdk/fortuna_client \
	        -Wl,--wrap=poll -o $(HOST_BUILD)/$$t ../sdk/ui/test/$$t.c ../sdk/ui/test/fake_backend.c $(UI_HOST_SRC) \
	        ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c && $(HOST_BUILD)/$$t || exit 1; \
	done
	cc $(HOST_CFLAGS) -std=gnu2x -D_DEFAULT_SOURCE -I ../programs/lualib/ui.so -I ../sdk/lua -I ../sdk/ui -I ../sdk/ui/test \
	    -I ../sdk/wm -I ../sdk/fortuna_client -Wl,--wrap=poll -o $(HOST_BUILD)/test_lui \
	    ../programs/lualib/ui.so/test/test_lui.c $(wildcard ../programs/lualib/ui.so/lui*.c) ../sdk/ui/test/fake_backend.c \
	    $(UI_HOST_SRC) ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c $(HOST_BUILD)/liblua.a -lm -ldl
	$(HOST_BUILD)/test_lui $(wildcard ../programs/lualib/ui.so/test/*.lua)
	mkdir -p $(HOST_BUILD)/vterm
	for f in $(wildcard ../sdk/vterm/src/*.c); do \
	    cc $(VTERM_HOST_CFLAGS) -c -o $(HOST_BUILD)/vterm/$$(basename $$f .c).o $$f || exit 1; \
	done
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -I ../sdk/vterm/include -o $(HOST_BUILD)/test_vterm \
	    ../sdk/vterm/test/test_vterm.c $(HOST_BUILD)/vterm/*.o
	$(HOST_BUILD)/test_vterm
	cc $(HOST_CFLAGS) -D_DEFAULT_SOURCE -DHAVE_UNISTD_H=1 -DHAVE_STDARG_H=1 -I ../sdk/zlib/include -o $(HOST_BUILD)/test_zlib \
	    ../sdk/zlib/test/test_zlib.c $(HOST_BUILD)/zlib/*.o
	$(HOST_BUILD)/test_zlib
	cc $(HOST_CFLAGS) -std=gnu11 -I ../sdk/vterm/include -I ../sdk/include -fsyntax-only ../programs/tests/vtdump/vtdump.c
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -I ../sdk/ui -I ../sdk/ui/term -I ../sdk/ui/test -I ../sdk/wm \
	    -I ../sdk/fortuna_client -I ../sdk/vterm/include -Wl,--wrap=poll -o $(HOST_BUILD)/test_ui_term \
	    ../sdk/ui/test/test_ui_term.c ../sdk/ui/test/fake_backend.c $(UI_HOST_SRC) $(wildcard ../sdk/ui/term/*.c) \
	    ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c $(HOST_BUILD)/vterm/*.o
	$(HOST_BUILD)/test_ui_term
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui -I ../sdk/ui/md -I ../sdk/ui/test -I ../sdk/wm \
	    -I ../sdk/fortuna_client -I ../sdk/md4c -Wl,--wrap=poll -o $(HOST_BUILD)/test_ui_md \
	    ../sdk/ui/test/test_ui_md.c ../sdk/ui/test/fake_backend.c $(UI_HOST_SRC) $(wildcard ../sdk/ui/md/*.c) ../sdk/md4c/md4c.c \
	    ../sdk/wm/wm_proto.c ../sdk/fortuna_client/fortuna_client.c
	$(HOST_BUILD)/test_ui_md
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/md -I ../sdk/md4c \
	    -o $(HOST_BUILD)/test_ui_md_doc ../sdk/ui/test/test_ui_md_doc.c ../sdk/ui/md/md_doc.c ../sdk/md4c/md4c.c
	$(HOST_BUILD)/test_ui_md_doc
	cc $(HOST_CFLAGS) -std=c2x -D_DEFAULT_SOURCE -fsanitize=undefined -I ../sdk/ui/md -I ../sdk/md4c \
	    -o $(HOST_BUILD)/test_ui_md_layout ../sdk/ui/test/test_ui_md_layout.c ../sdk/ui/md/md_layout.c \
	    ../sdk/ui/md/md_doc.c ../sdk/md4c/md4c.c
	$(HOST_BUILD)/test_ui_md_layout
	@$(MAKE) --no-print-directory test-sdk
	@python3 ../test/examples/check.py --self-test --build $(abspath $(HOST_BUILD))/examples-selftest

# The SDK's two build recipes (sdk/ace-program.cmake, sdk/ace.mk) must make
# the same program and module: build sdk/example with each and compare the
# bytes. The SDK's Lua headers must be Lua's own (programs/lua/).
SDK_TEST = $(abspath $(HOST_BUILD))/sdk
# Board tests (test/board/README.md): drives sh over UART0 from this machine.
board-test:
	python3 ../test/board/run.py --uart '$(UART_PORT)' $(BOARD_TEST_ARGS)

# The inline examples of doc/ (test/examples/check.py): C blocks built with the
# SDK, Lua blocks parsed. Not part of `make test`, except the checker's own test.
examples-test:
	@python3 ../test/examples/check.py --build $(abspath $(HOST_BUILD))/examples

test-sdk:
	@if ! command -v xtensa-esp32s3-elf-gcc >/dev/null; then \
	    echo "test-sdk: skipped (no ESP-IDF toolchain: source load-esp32.sh)"; exit 0; fi; \
	rm -rf $(SDK_TEST) && \
	$(MAKE) -s -C ../sdk/example ACE_BUILD=$(SDK_TEST)/make >/dev/null && \
	cmake -S ../sdk/example -B $(SDK_TEST)/cmake >/dev/null && \
	cmake --build $(SDK_TEST)/cmake >/dev/null && \
	cmp $(SDK_TEST)/make/hello $(SDK_TEST)/cmake/hello && \
	cmp $(SDK_TEST)/make/hellomod.so $(SDK_TEST)/cmake/hellomod.so && \
	for h in lua.h luaconf.h lauxlib.h lualib.h; do cmp ../programs/lua/$$h ../sdk/lua/$$h || exit 1; done && \
	echo "test-sdk: sdk/example built with make and with CMake: identical; Lua headers match"

# Compilation database for clangd. The firmware's entries come from the one
# ESP-IDF's CMake writes on every build (Bear would need a full rebuild to see
# them); Bear adds the host test builds, which CMake never runs.
bear: all
	cp $(BUILD_DIR)/compile_commands.json compile_commands.json
	bear --append --output compile_commands.json -- $(MAKE) test

# Schematic netlist, exported by KiCad and condensed by tools/netlist.py.
SCHEMATIC    = $(abspath ../schematic/ace-of-clubs.kicad_sch)
NETLIST      = $(abspath build/netlist.net)
KICAD_CLI   ?= $(shell command -v kicad-cli || echo flatpak run --command=kicad-cli org.kicad.KiCad)

netlist:
	@mkdir -p build
	@$(KICAD_CLI) sch export netlist -o $(NETLIST) $(SCHEMATIC) > /dev/null
	@python3 tools/netlist.py $(NETLIST)

# Hard reset through the native USB's reset control; nothing is written.
reset: idf-env
	esptool -p $(PORT) --after hard-reset chip-id

erase: idf-env
	$(IDF) erase-flash

clean:
	rm -rf $(BUILD_DIR)

distclean:
	rm -rf build sdkconfig sdkconfig.old
