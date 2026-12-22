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
#   make test        run the host unit tests that changed (no board, no ESP-IDF needed;
#                    make test-all reruns every one),
#                    and check the SDK's two build recipes agree (with ESP-IDF)
#   make board-test-off  turn test mode off (after a killed board run)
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

.PHONY: idf-env art all check flash serial run monitor menuconfig size test test-all teal-check test-sdk examples-test doc-check board-test board-test-off bear netlist reset erase clean distclean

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

# Unit tests for the pure-C parts of the kernel, built for this machine. The
# rules are in test/host.mk (incremental: a stamp per test; `make test-all` reruns
# everything; J=<n> sets the parallel jobs).
HOST_BUILD   = build/host
J           ?= $(shell nproc)

test:
	@mkdir -p $(HOST_BUILD)
	@touch $(HOST_BUILD)/.start
	@$(MAKE) --no-print-directory -s -j$(J) -f ../test/host.mk HOST_BUILD=$(HOST_BUILD) test
	@echo "host tests: $$(find $(HOST_BUILD) -maxdepth 1 -name '*.ok' -newer $(HOST_BUILD)/.start | wc -l) ran, $$(find $(HOST_BUILD) -maxdepth 1 -name '*.ok' ! -newer $(HOST_BUILD)/.start | wc -l) up to date"
	@$(MAKE) --no-print-directory teal-check

# The Teal declarations and a fixture type-check with the vendored compiler (5.4a2).
teal-check:
	@../test/teal/check.sh

test-all:
	rm -f $(HOST_BUILD)/*.ok
	@$(MAKE) --no-print-directory test

# The SDK's two build recipes (sdk/ace-program.cmake, sdk/ace.mk) must make
# the same program and module: build sdk/example with each and compare the
# bytes. The SDK's Lua headers must be Lua's own (programs/sh/lua/).
SDK_TEST = $(abspath $(HOST_BUILD))/sdk
# Board tests (test/board/README.md): drives sh over UART0 from this machine.
board-test:
	python3 ../test/board/run.py --uart '$(UART_PORT)' $(BOARD_TEST_ARGS)

# The UI art sheet (art/ui/sheet.png) into the C files the programs embed, and its guide
# picture. Needs Pillow; nothing else does (the C files are committed).
art:
	python3 -I tools/art.py import ../art/ui/sheet.png ../art/ui/sheet.txt
	python3 -I tools/art.py guide ../art/ui/sheet.png ../art/ui/sheet.txt ../art/ui/guide.png

# Turn test mode off and reboot, for a board a killed or failed board run left in it.
board-test-off:
	python3 ../test/board/run.py --test-mode-off

# The inline examples of doc/ (test/examples/check.py): C blocks built with the
# SDK, Lua blocks parsed. Not part of `make test`, except the checker's own test.
examples-test:
	@python3 ../test/examples/check.py --build $(abspath $(HOST_BUILD))/examples

# The links of doc/ (kernel/tools/doc-links.py): files, anchors, README lists, unique names.
doc-check:
	@python3 tools/doc-links.py

test-sdk:
	@if ! command -v xtensa-esp32s3-elf-gcc >/dev/null; then \
	    echo "test-sdk: skipped (no ESP-IDF toolchain: source load-esp32.sh)"; exit 0; fi; \
	rm -rf $(SDK_TEST) && \
	$(MAKE) -s -C ../sdk/example ACE_BUILD=$(SDK_TEST)/make >/dev/null && \
	cmake -S ../sdk/example -B $(SDK_TEST)/cmake >/dev/null && \
	cmake --build $(SDK_TEST)/cmake >/dev/null && \
	cmp $(SDK_TEST)/make/hello $(SDK_TEST)/cmake/hello && \
	cmp $(SDK_TEST)/make/hellomod.so $(SDK_TEST)/cmake/hellomod.so && \
	cmp $(SDK_TEST)/make/libhello.so.1 $(SDK_TEST)/cmake/libhello.so.1 && \
	cmp $(SDK_TEST)/make/hellouse $(SDK_TEST)/cmake/hellouse && \
	if $(MAKE) -s -C ../test/sdk-libvar ACE_BUILD=$(SDK_TEST)/libvar $(SDK_TEST)/libvar/usevar >$(SDK_TEST)/libvar.log 2>&1; then \
	    echo "test-sdk: a program using a library's variable was built"; exit 1; fi && \
	grep -q "uses libvar_counter, a variable of libvar.so.1" $(SDK_TEST)/libvar.log || \
	    { cat $(SDK_TEST)/libvar.log; exit 1; } && \
	$(MAKE) -s -j4 -C ../test/sdk-uses ACE_BUILD=$(SDK_TEST)/uses-make $(SDK_TEST)/uses-make/uses >/dev/null && \
	cmake -S ../test/sdk-uses -B $(SDK_TEST)/uses-cmake >/dev/null && \
	cmake --build $(SDK_TEST)/uses-cmake >/dev/null && \
	cmp $(SDK_TEST)/uses-make/uses $(SDK_TEST)/uses-cmake/uses && \
	for h in lua.h luaconf.h lauxlib.h lualib.h; do cmp ../programs/sh/lua/$$h ../sdk/lua/$$h || exit 1; done && \
	echo "test-sdk: sdk/example built with make and with CMake: identical; Lua headers match; library variables refused; ACE_USES builds"

# Compilation database for clangd. The firmware's entries come from the one
# ESP-IDF's CMake writes on every build (Bear would need a full rebuild to see
# them); Bear adds the host test builds, which CMake never runs.
bear: all
	cp $(BUILD_DIR)/compile_commands.json compile_commands.json
	bear --append --output compile_commands.json -- $(MAKE) test-all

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
