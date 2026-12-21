# Credits

Ace of Clubs stands on the work of others. This page lists every library and
program whose code is included in this repository or linked into the firmware,
with its author, its licence and where it lives. Each folder keeps the
upstream licence file (or the notes saying where the code came from), and the
sources are unchanged unless said otherwise. The project's own code is under
the AGPL-3.0 (`LICENSE` in the repository root).

## In the firmware and the programs

| Name | Version | Licence | Where |
|---|---|---|---|
| ESP-IDF | 6.1.1 | Apache 2.0 | the build toolchain |
| elf_loader | 2.1.0 | Apache 2.0 | `kernel/managed_components/` |
| cmake_utilities | 0.5.3 | Apache 2.0 | `kernel/managed_components/` |
| sbase | upstream | MIT | `programs/sbase/` |
| neatvi | cdc7612 | ISC | `programs/sh/vi/` |
| Lua | 5.5.1 | MIT | `programs/sh/lua/` |
| LuaSocket | 3.0.0 | MIT | `programs/luasocket/` |
| musl regex (TRE) | 1.2.5 | MIT | `programs/sbase-port/musl/` |
| Teal | 0.24.8 | MIT | `programs/teal/` |
| argparse | 0.7.2 | MIT | `programs/teal/` |
| RunCPM | 6.9 | MIT | `programs/sh/cpm/runcpm/` |
| Frotz | 2.55 | GPL-2.0-or-later | `programs/lib/frotz/` |

**ESP-IDF** (Espressif Systems) is the framework the kernel is built on. It
brings FreeRTOS, lwIP (the TCP/IP stack), mbed TLS (TLS), FatFs (the FAT file
system on the SD card) and the Wi-Fi stack. These come as part of ESP-IDF
and are not copied into this repository.

**elf_loader** and **cmake_utilities** (Espressif) are ESP-IDF managed
components, downloaded by the build (`kernel/dependencies.lock`).

**sbase** (suckless.org, started by Connor Lane Smith) is the source of the
Unix tools: `ls`, `cat`, `grep`, `sed`, `find` and the rest. The files are
unchanged; `programs/sbase-port/` holds the glue that lets them build.

**neatvi** (Ali Gholami Rudi) is `vi`, the text editor. Its regular
expression engine is also used by the SDK (`sdk/regex/`).

**Lua** (Lua.org, PUC-Rio) is the interpreter behind `lua` and the Lua
bindings; the licence is in the header `lua.h`. The headers for C modules are
in `sdk/lua/`.

**LuaSocket** (Diego Nehab) is the `socket` Lua library. LuaSec (Bruno Silvestre
and others) is not included: the `ssl` module is our own subset that follows
LuaSec 1.3.2's API, on top of the kernel's TLS.

**musl** (Rich Felker and others) supplies the regular expression code used by
`grep` and `sed`, which is TRE (Ville Laurikari). The files are unchanged;
`include/regex.h` is musl's too.

**Teal** (Hisham Muhammad) is the typed Lua dialect behind `tl`; its
command-line parser is **argparse** (Peter Melnichenko). Both are upstream's
files; `programs/teal-port/` patches `tl.lua` at build time.

**RunCPM** (Marcelo Dantas) is the CP/M 2.2 emulator behind `cpm`. Only the
files the build uses are vendored; the changes are marked `ace:` and listed in
`programs/sh/cpm/runcpm/README.ace`.

**Frotz** (David Griffith and others) is the Z-machine core of `frotz` and
`dfrotz`; `dfrotz` is its `dumb` front end.

## In the SDK

| Name | Version | Licence | Where |
|---|---|---|---|
| libvterm | 0.3.3 | MIT | `sdk/vterm/` |
| md4c | 0.5.3 | MIT | `sdk/md4c/` |
| minimp3 | eeac2cf | CC0 | `sdk/mp3/` |
| zlib | 1.4 | zlib | `sdk/zlib/` |
| libgit2 | 1.9.7 | GPLv2 + linking exception | `sdk/libgit2/` |
| libgit2 examples (lg2) | 1.9.7 | CC0 | `programs/sh/git/` |
| regex (from neatvi) | cdc7612 | ISC | `sdk/regex/` |
| fortuna_client | protocol 8 | card repo | `sdk/fortuna_client/` |
| cJSON | 1.7.19 | MIT | `sdk/cjson/` |
| Monocypher | 4.0.2 | CC0 or BSD-2-Clause | `sdk/monocypher/` |
| JPEGDEC | ff585f2 | Apache 2.0 | `sdk/jpegdec/` |
| libspng | 0.7.4 | BSD-2-Clause, libpng-2.0 | `sdk/spng/` |
| stb_image | 2.34 | public domain or MIT | `sdk/stb/` |
| micromod | 83b5d9a | BSD-3-Clause | `sdk/mod/` |
| libxm | f39f47c | WTFPL 2 | `sdk/xm/` |
| yxml | 6650790 | MIT | `sdk/yxml/` |

**libvterm** (Paul Evans) is the terminal emulator inside the `term` program
and the terminal widget.

**md4c** (Martin Mitas) parses the Markdown shown by the document view widget,
`mdview` and the Help application.

**minimp3** (lieff) decodes MP3 for the audio file reader (`play`, `player`,
the game library). Only `minimp3.h` is vendored, unchanged.

**zlib** (Jean-loup Gailly and Mark Adler) is used by `gzip` and `gunzip`.

**libgit2** (the libgit2 contributors) is the Git library behind `git`, whose
front-end is libgit2's example program `lg2` (CC0). libgit2 brings, in
`sdk/libgit2/deps/`: **PCRE2** (Philip Hazel; BSD-3-Clause with
the PCRE2 exception), **llhttp** (Fedor Indutny; MIT), **LibXDiff** (Davide
Libenzi; LGPL 2.1, as libgit2 ships it) and **sha1dc** (Marc Stevens and Dan
Shumow; MIT, in `src/util/hash/sha1dc/`). All the terms are in
`sdk/libgit2/COPYING`.

**fortuna_client** is the client library of the graphics card, from the
Fortuna Graphics Card repository
(<https://github.com/fortuna-computers/fortuna-graphics-card>), vendored
unchanged by `sdk/fortuna_client/update.sh`.

**cJSON** (Dave Gamble) reads and writes JSON. **Monocypher** (Loup Vaillant
and others) is the cryptography of `ssh` and `sshd`. **JPEGDEC** (Larry Bank),
**libspng** (Randy) and **stb_image** (Sean Barrett) decode JPEG, PNG and GIF
or BMP for the image library. **micromod** (Martin Cameron) plays MOD files and
**libxm** (Artefact2) XM files. **yxml** (Yoran Heling) parses the XML of the
feed library. Each folder's `README.ace` says what was copied and what is ours.

## Fonts, pictures and data

- The fonts of `/sys/fonts`: **Terminus** (Dimitar Toshkov Zhekov, SIL Open
  Font License 1.1) and the X11 **misc-fixed** 6x10 (public domain); see
  `programs/fonts/README`.
- The Ace of Clubs card in the About box is "01 of clubs A" by David Bellot,
  LGPL 2.1 or later ([Wikimedia Commons](https://commons.wikimedia.org/wiki/File:01_of_clubs_A.svg)).
- The stories in `/sys/zcode`, the CHIP-8 programs in `/sys/chip8` and the
  files of the CP/M drives each have their authors and licences listed in a
  `SOURCES.md`: [stories](https://github.com/fortuna-computers/ace-of-clubs/blob/master/programs/zcode/SOURCES.md),
  [CHIP-8](https://github.com/fortuna-computers/ace-of-clubs/blob/master/programs/chip8/SOURCES.md),
  [CP/M](https://github.com/fortuna-computers/ace-of-clubs/blob/master/programs/sh/cpm/disk/SOURCES.md).

## Hardware

The card's firmware runs on a Raspberry Pi Pico 2 (RP2350). Its source and
credits are in the graphics card repository linked above.
