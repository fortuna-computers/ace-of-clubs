# Ace of Clubs program SDK

Everything needed to build a program for Ace of Clubs outside the firmware
tree: the program headers (`include/`), the list of system calls
(`symbols.txt`), the build recipes (`ace.mk` for make, `ace-program.cmake` for
CMake), the graphics card's client library (`fortuna_client/`), the window
manager's client library (`wm/`), the widget library (`ui/`) and libvterm
(`vterm/`), the WAV, MP3 and MOD readers (`wav/` 11.10a, `mp3/` 11.11b, `mod/` 11.12a with micromod, BSD-3, see `mod/LICENSE`, and `audiofile/`, one reader over both, 11.11c). `util/` (shared program helpers, 16.26: `net_util.h`). `example/` is a sample program, Lua module, and shared library with a program that uses it (16.58b; `ace_library`, [`doc/developer/shared-libraries.md`](../doc/developer/shared-libraries.md)).

The documentation is in `doc/developer/` (the single source of truth; start at
[`doc/developer/getting-started-sdk.md`](../doc/developer/getting-started-sdk.md)).
