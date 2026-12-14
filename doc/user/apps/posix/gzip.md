# gzip and gunzip

Compress and decompress files in the gzip format (deflate, as made by GNU
`gzip` on other systems). They are our own small programs built on
[zlib](../../../developer/zlib.md), not the GNU ones, so they have fewer options.

    gzip [-cdfk1-9] [file...]
    gunzip [-cfk] [file...]

| Option | Meaning |
|---|---|
| `-c` | write to the standard output and keep the input |
| `-d` | decompress (`gzip -d` is `gunzip`) |
| `-f` | overwrite an existing output; write compressed data to a terminal; with `-c -d`, pass input that is not gzip through unchanged |
| `-k` | keep the input file |
| `-1` ... `-9` | the compression level (default 6): 1 is fastest, 9 smallest |

With no file, or `-`, they read the standard input and write the standard
output. `gzip` refuses to write compressed data to a terminal unless `-f` is
given.

## File names

- `gzip f` writes `f.gz` and removes `f` once `f.gz` is complete. A name that
  already ends in `.gz` is an error (`f.gz: already has .gz suffix`).
- `gunzip f.gz` writes `f`; `f.tgz` becomes `f.tar`. Any other name is an
  error (`f: unknown suffix`), unless `-c` is given.
- If the output exists, the file is skipped (`f.gz: already exists`), unless
  `-f` is given.
- On any error the partial output is removed and the input is kept.
- The file's name and time are not stored in the `.gz` file.

## Errors

A message names the program, the file and the reason, for example
`gunzip: bad.gz: not in gzip format` or `gunzip: cut.gz: unexpected end of
file`. The tools go on with the next file; the exit status is 1 if any file
failed, else 0. Usage errors print the usage line and exit 1.

A `.gz` file with several members (several `gzip` outputs joined) is
decompressed whole.

## Not provided

`-r`, `-l`, `-t`, `-n`, `-N`, `-S`, `-v`, and `zcat` (use `gunzip -c`).

Memory: compressing at level 6 takes about 256 KB of RAM, decompressing about
44 KB.
