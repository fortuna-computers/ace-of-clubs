# 16.58b Shared libraries: the SDK

## Goal
The SDK builds shared libraries and links programs against them, the same in CMake
(`sdk/ace-program.cmake`) and make (`sdk/ace.mk`), with the build-time symbol check aware of
them. Needs 16.58a (the loader and a minimal `ace_library`).

## Decisions
`.claude/modules/kernel/loader.md`, decision "Shared libraries (16.58)". What the code needs beyond it:
- CMake: `ace_library(name VERSION n SOURCES ... [NEEDS other...] [CFLAGS ...])` builds
  `lib<name>.so.<n>` (soname the same), its unstripped `.debug` kept as for programs.
  `ace_program(... USES ui view)` and `ace_lua_module(... USES ...)` link
  `-L<libdir> -l:libui.so.1 ...` against the **unstripped** libraries (ld needs their dynamic
  symbols; the stripped ones keep them too, either is fine) and depend on them.
  One table maps a short name to file, version and needs: `ui -> libui.so.1 (wm)`, etc.; fold
  it into data (a CMake list), not a chain of `if`s.
- make: `ACE_USES = ui view` does the same; `ACE_STATIC_LIBS` is not needed (static is
  `SOURCES`/a prerequisite, as today). Where an outside project gets the `.so` files from:
  the SDK builds them on demand into its build directory (`ace.mk`'s and CMake's), from the
  same sources; the board runs `/sys/lib`'s. A version mismatch between the two is what `.so.N`
  catches.
- `sdk/check_program.cmake` gets `-D LIBS=<paths>`: an undefined name is fine if the kernel
  exports it (as now) or one of those libraries defines it as a **function**
  (`nm -D --defined-only`, type `T`); a name a library defines as data (`D`, `B`, `R`) fails
  the build with "`<prog>` uses `<name>`, a variable of `<lib>`: libraries share functions only".
  Libraries themselves get the same check (their `NEEDS` as `LIBS`).
- The versions start at 1 for every library.

## Steps
1. `ace_library` complete in `ace-program.cmake` (VERSION, NEEDS, the table), `USES` for
   `ace_program`/`ace_lua_module`; the minimal version from 16.58a replaced; `libdltest` moved
   onto it.
2. The same in `ace.mk`; `make test`'s comparison of the two (`sdk/example` built both ways,
   identical files) extended: `sdk/example` gets a tiny library of its own or uses `libdltest`'s
   pattern, so both build paths produce byte-identical `.so` and program.
3. `check_program.cmake`: `LIBS`, functions-only rule. Host-checkable: a CMake test (or `make
   test` step) building a program that imports a library variable must fail with the message.
4. Docs: new page `doc/developer/shared-libraries.md` (what they are, `USES`/`ACE_USES`, the
   list of libraries comes in 16.58c/d, versions, functions only, static alternative, errors at
   run time), linked from `doc/README.md` and `doc/developer/README.md`;
   `doc/developer/getting-started-sdk.md` (the `USES` line), `doc/internals/build.md`
   (`ace_library`), `sdk/README.md`. Loader module file: the "Programs" section's build notes.

## Tests
- `make test` (host): the two build paths agree; the data-import check fails as expected.
- Board: `dltest` (from 16.58a) still passes with `libdltest` built by the new rule.
