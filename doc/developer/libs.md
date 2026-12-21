# Other libraries in the SDK

Besides the [zlib](zlib.md), [libgit2](libgit2.md) and audio readers
([WAV](wav.md), [MP3](mp3.md), [MOD](mod.md), [XM](xm.md)), the [image library](image.md), the [util library](util.md), the [HTTP library](http.md), the [FTP library](lib-ftp.md), the [Gopher library](lib-gopher.md), the [feed library](lib-rss.md) and the [Gemini library](lib-gemini.md), the SDK carries four third-party
libraries. Each is upstream's code, unchanged, and a static part of your program
(libvterm, md4c and the regex also come inside the [shared libraries](shared-libraries.md)
`uiterm`, `uiview` and `uicode`, which `/sys`'s programs use):
nothing here is in the kernel's ABI. Add the library's sources to the program
(`SOURCES` in CMake, a prerequisite in make, as for [zlib](zlib.md)) and, where
the table says so, a `-I` for its header. Their sources warn under `-Wall
-Wextra`, so build the program with `-w` (`CFLAGS -w` in CMake).

| Library | What it is | Sources | Header path |
|---|---|---|---|
| libvterm | terminal emulator | `ACE_VTERM` | already in the SDK's flags |
| md4c 0.5.3 | Markdown parser | `sdk/md4c/md4c.c` | already in the SDK's flags |
| stb_image 2.34 | PNG, JPEG, GIF and BMP decoder (from memory; no stdio, no thread-local error text) | `ACE_STB` (`sdk/stb/stb_image.c`; `ACE_IMAGE` adds [`<image.h>`](image.md)) | already in the SDK's flags |
| JPEGDEC (ff585f2) | JPEG decoder with scaled output (1/2, 1/4, 1/8); progressive files only as a DC-only 1/8 picture. Upstream's C API, `JPEG_openRAM`, `JPEG_decode` | `ACE_JPEGDEC` (`sdk/jpegdec/jpegdec.c`) | already in the SDK's flags; include `<jpegdec.h>` |
| libspng 0.7.4 | PNG decoder that reads row by row (`spng_decode_row`) | `ACE_SPNG` (`sdk/spng/spng_ace.c` and zlib) | already in the SDK's flags |
| cJSON 1.7.19 | JSON parser and printer: [`<cJSON.h>`](json.md) | `ACE_CJSON` (`sdk/cjson/cJSON.c`) | already in the SDK's flags |
| neatvi's regex | regular expressions | `sdk/regex/ace_regex.c` | `-I sdk/regex` |
| Monocypher 4.0.2 | cryptography | `sdk/monocypher/monocypher.c` (and `monocypher-ed25519.c`) | `-I sdk/monocypher` |

The libraries are the same that the system's own programs use: the terminal
(`term`), the Markdown viewer (`mdview`, Help), the code editor widget and the
`ssh` client.

## libvterm

A terminal emulator: you feed it the bytes a program wrote and it keeps the
screen (cells, colors, scrollback callbacks). `<vterm.h>` is libvterm's own
header; its documentation is upstream's
(<https://www.leonerd.org.uk/code/libvterm/>). A program that wants a terminal
in a window does not use it directly: it uses the widget
[ui_term.h](gui/ui-term.md), which wraps it. To run a shell behind it, see the
[pseudo-terminal example](examples/ex-pty.md) and [pty.h](posix/pty.md).

## md4c

A SAX-style Markdown parser (CommonMark, with tables, task lists and
strikethrough): `md_parse(text, size, &parser, userdata)` calls your callbacks
for each block, span and piece of text. It allocates a small work area per call
with the program's `malloc`. To show a Markdown document in a window, use the
widget [ui_view.h](gui/ui-view.md) instead.

## Regular expressions

The C library has no `<regex.h>`. The SDK carries neatvi's small engine
(extended syntax) under renamed functions, so the names cannot clash with a
future C library: include `"ace_regex.h"` (not `<regex.h>`) and use
`ace_re_comp`, `ace_re_exec`, `ace_re_error`, `ace_re_free`, with the types
`ace_re_t` and `ace_re_match_t`. They follow POSIX's `regcomp`, `regexec`,
`regerror` and `regfree`: the same arguments and flags (`REG_EXTENDED`,
`REG_ICASE`, `REG_NEWLINE`, `REG_NOTBOL`, ...), with these differences:

- The pattern and the subject are `char *` (not `const`), and a match is
  `{ long rm_so, rm_eo; }`.
- `ace_re_comp` returns 1 (not a `REG_*` code) for a bad pattern, and
  `ace_re_error` writes nothing.
- An empty subject never matches, not even `^$`.
- `\<` and `\>` at the first byte passed to `ace_re_exec` see no earlier
  character: to search from the middle of a string, pass a pointer into it with
  `REG_NOTBOL`.

`grep` and `sed` (sbase) do not use it: they have musl's regex built in.

```c
#include "ace_regex.h"

ace_re_t re;
ace_re_match_t m[1];
if (ace_re_comp(&re, "[0-9]+", REG_EXTENDED) == 0) {
    char text[] = "room 42";
    if (ace_re_exec(&re, text, 1, m, 0) == 0)
        printf("match at %ld..%ld\n", m[0].rm_so, m[0].rm_eo);
    ace_re_free(&re);
}
```

## Monocypher

A small, allocation-free cryptography library: ChaCha20, Poly1305 and
authenticated encryption (`crypto_aead_*`), BLAKE2b, Argon2, X25519 key
exchange, EdDSA signatures, and `crypto_wipe` to clear secrets. The manual is
upstream's (<https://monocypher.org/manual/>). `monocypher-ed25519.c` adds the
SHA-512 variant of Ed25519 (what SSH uses) and SHA-512.

It makes no system calls, so it knows no source of random numbers: get the
secret keys from `getentropy` (see [unistd.h](posix/unistd.md)). The `ssh`
client is the example of its use.

## RunCPM

The `cpm` program embeds RunCPM 6.9 (commit 3c11bdb, MIT license, by Marcelo Dantas), a
Z80 and CP/M 2.2 emulator, in `programs/sh/cpm/runcpm/`. It is not an SDK library: only
`cpm` uses it, its two host-layer hooks are listed in `programs/sh/cpm/runcpm/README.ace`,
and the Ace host layer (drives, console, directory search) is
`programs/sh/cpm/abstraction_ace.h`. See [cpm](../user/apps/shell/cpm.md).
