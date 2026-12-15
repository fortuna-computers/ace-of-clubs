# stdio.h

Standard input and output: streams, formatted output and files. `stdin`, `stdout`
and `stderr` are the process's own streams, on its terminal (or what `sh` redirected them to).

## Functions

**Supported:** `printf`, `fprintf`, `sprintf`, `snprintf`, `sscanf`, `vprintf`, `vfprintf`, `vsnprintf`, `puts`, `fputs`, `fputc`, `putc`, `putchar`, `fgets`, `fgetc`, `getc`, `getchar`, `fwrite`, `fread`, `fflush`, `fopen`, `fclose`, `fdopen`, `fileno`, `fseek`, `ftell`, `feof`, `ferror`, `clearerr`, `remove`, `rename`, `perror`, `setvbuf`, `ungetc`, `freopen`, `tmpfile`, `tmpnam`, `fmemopen`

**Not supported:** `scanf`, `fscanf`, `vsprintf`, `vsscanf`, `getline`, `getdelim`, `rewind`, `fgetpos`, `fsetpos`, `mkstemp`, `dprintf`, `asprintf`, `popen`

## Different from POSIX

- `fopen`, `freopen`, `remove` and `rename`: a relative path starts at the process's current directory. Streams are the process's own and are closed when it ends.
- `freopen(NULL, mode, f)` (change the mode only) fails with `EINVAL` and closes `f`.
- `fdopen` does not check the mode against how the descriptor was opened; the file itself refuses a read or a write it does not allow.
- `fmemopen` supports only `"r"` and `"rb"`: it reads a copy of the buffer.
- `tmpfile` makes a nameless read-write file in PSRAM, up to 1 MB (`EFBIG` after that). `tmpnam` is available.
- `perror` writes to the process's own standard error.
- After `close(fd)` a stream on that descriptor keeps working until `fclose`. After `dup2`, the streams on the target descriptor follow it.
- `rename` replaces an existing file or empty directory, as POSIX says, but is not atomic on FAT. Moving a folder into itself fails with `EINVAL`; on FAT the names are compared ignoring case (`/sd/Photos` into `/sd/photos/x`).

The compiler often turns `printf("text\n")` into `puts("text")`; both are available.
