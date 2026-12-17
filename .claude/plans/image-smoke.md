# 17.6a: `stb_image` vendored, and a smoke test on the board

## Goal
Bring in the decoder and find out, on the board, whether it links against the program ABI, how fast it is and how much memory it takes, before the image library is built on it. Ends with a report to Andre.

## Decisions
- `.claude/modules/apps/image.md`, entry "Images in documents (17.6)", item "Decoder".
- Source: `stb_image.h` from https://github.com/nothings/stb (the newest tagged/dated version of `stb_image.h`, v2.30 at the time of writing; record the commit). Vendored unchanged in `sdk/stb/` with its license (the file's own public-domain/MIT notice) and a `README.ace` like `sdk/md4c/README.ace` (version, URL, date, what was left out, how to update).
- One compiled unit `sdk/stb/stb_image.c`: defines `STB_IMAGE_IMPLEMENTATION`, `STBI_ONLY_PNG`, `STBI_ONLY_JPEG`, `STBI_ONLY_GIF`, `STBI_ONLY_BMP`, `STBI_NO_STDIO`, `STBI_NO_LINEAR`, `STBI_NO_HDR`, `STBI_NO_SIMD`, `STBI_ASSERT(x)` as `((void)0)`, then includes the header. If the SDK's warning flags trip on upstream code, silence them in this file only with `#pragma GCC diagnostic` lines naming each warning (not `-w`), and list them in `README.ace`.
- Recipe `ACE_STB := $(ACE_SDK)/stb/stb_image.c` in `sdk/ace.mk` and `set(ACE_STB ...)` in `sdk/ace-program.cmake`, next to `ACE_MP3`; `-I $(ACE_SDK)/stb` in both include lists (`sdk/ace.mk:40`, `sdk/ace-program.cmake:54`). 17.6b's `ACE_IMAGE` will include it.
- The symbol check (`sdk/check_program.cmake`, `sdk/symbols.txt`) must pass: `realloc`, `abs`, `pow`, `ldexp` are exported (`sdk/symbols.txt:66,73,133,142`). If something else is missing, stop and report (adding to the ABI is Andre's call).
- Smoke program `programs/tests/imgsmoke/imgsmoke.c`, modeled on `programs/tests/mp3smoke/mp3smoke.c`: `imgsmoke FILE...`; per file: read it whole, `stbi_info_from_memory` (size, channels), `stbi_load_from_memory` with 3 channels, then print `FILE: W x H, C channels, decode N ms, peak +K KB` (peak from `ace_mem_info` PSRAM `free` before and the lowest seen... simply: free before, free right after decode with the pixels still held, so the figure is what decoding keeps) or `FILE: error: stbi_failure_reason()`. Exit 1 if any file failed. Stack: start at 16 KB in `rom.cmake` (`program_stack_size_imgsmoke`), raise it if it crashes, and report the final figure.
- Fixtures in `programs/tests/` (into `/sys/tests`, like `hello.txt.gz`): `img.png` (64x48, palette or RGB), `img.jpg` (baseline, 64x48), `imgp.jpg` (progressive, 64x48), `img.gif` (64x48), `img.bmp` (24-bit, 64x48), each under 2 KB; plus a larger photo-like `big.jpg` of about 800x600 (under 100 KB) for the timing. Made on the PC with ImageMagick or Python if present (ask Andre before installing anything); the commands go in `programs/tests/imgsmoke/README`.

## Steps
1. Vendor `stb_image.h`, write `stb_image.c`, `README.ace`, the recipes.
2. `imgsmoke` and the fixtures; `rom.cmake` entries.
3. Build (`make` in `kernel/`), flash, run `imgsmoke /sys/tests/img.* /sys/tests/imgp.jpg /sys/tests/big.jpg` through `kernel/tools/kshell-drive.sh`.
4. **Stop and report to Andre**: the printed lines, the program's size growth (`ls -l /sys/tests/imgsmoke` against `mp3smoke`), the stack needed, any warning silenced. Wait for his OK before 17.6b.
5. Code map in `.claude/modules/apps/image.md` (`sdk/stb/*`, `imgsmoke`, fixtures, recipes); add the module to `.claude/design.md`'s module index if not there; `.claude/COVERAGE.md`: `imgsmoke` is run by hand (like `mp3smoke`) until 17.6b's `images.t`.

## Tests
- Host: none (vendored code; 17.6b tests through it).
- Board: the smoke run above. Expected: all six files decode with the right sizes; `big.jpg` well under a second.

## Docs
`doc/developer/libs.md` (the vendored libraries list, if it lists md4c/minimp3): add `stb_image` with version and license.

## Open
Nothing; the figures from step 4 go into the module file's Decisions as "as measured".
