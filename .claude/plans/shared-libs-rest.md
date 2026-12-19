# 16.58d Shared libraries: zlib, image, view, code, term

## Goal
The remaining libraries of decision "Shared libraries (16.58)" (`.claude/modules/kernel/loader.md`),
and the `/sys` programs that use them. Needs 16.58c.

## Decisions
That entry. Contents:
- `libz.so.1`: `ACE_ZLIB` (zlib's own soname; `-w` as zlib's sources warn).
- `libimage.so.1`: `ACE_IMAGE` minus zlib (`image*.c`, JPEGDEC, spng's glue, stb_image), NEEDS z.
- `libuiview.so.1`: `sdk/ui/view/*.c` + `md4c.c`, NEEDS ui, image.
- `libuicode.so.1`: `sdk/ui/code/*.c` + `sdk/regex/ace_regex.c`, NEEDS ui.
- `libuiterm.so.1`: `sdk/ui/term/*.c` + libvterm (`-w`), NEEDS ui.
- `ACE_UI_BM` (9 KB) and the HTTP/FTP/Gopher/mail/util libraries stay static.
- libgit2 stays static but its zlib comes from `libz` (`ACE_LIBGIT2` without `${ACE_ZLIB}` when
  the program `USES z`).

## Steps
1. Record flash use as in 16.58c step 1.
2. `rom.cmake`: build the five libraries; switch users: zlib (`gzip`, `gunzip`, `git`, `http`
   users through `ACE_HTTP`, `pixed`, `imgview`), image (`imgview`, `imgsmoke`, everything with
   `ACE_UI_VIEW`), view (`mdview`, `help`, `gopherwin`, `ide`, `uitest`), code (`ide`,
   `uitest`), term (`term`, `ide`). Grep `rom.cmake` for each `ACE_*` to be sure.
   `readelf -d` each.
3. `img_palette` (`sdk/image/image.h:25`) is a public variable: no `/sys` program used it on
   2026-12-19; if the check finds a user, give it a function (`img_palette_rgb(i)`) and update
   `doc/developer/image.md`. Same for `code_lang_*`/`code_default_style`
   (`sdk/ui/code/code_syntax.h`), which are internal to the code editor.
4. Measure; before/after in the commit message (and `doc/internals/memory.md` if it lists it).
5. Docs: `doc/developer/shared-libraries.md` lists the five; `doc/developer/zlib.md`,
   `image.md`, `libs.md` (libvterm, md4c, regex rows: now inside libraries for `/sys`; outside
   projects use `USES` or the sources), `doc/developer/gui/` pages for view, code editor and term.

## Tests
- Full board battery (`/test`): `gzip.t`, `git.t`, `images.t`, `imgview.t`, `mdview.t`,
  `help.t`, `gopherwin.t`, `ide.t`, `pixed.t`, terminal tests cover the switched programs.
- `make test` on the host is unaffected (host tests link the sources statically).
