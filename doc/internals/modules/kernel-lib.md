# path.h and utf8.h

Path handling: turn a path that may be relative into a clean absolute one.
The VFS takes only absolute paths, so the kernel (a process's current
directory) and kshell resolve paths before using them. Pure C, no ESP-IDF.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`path_resolve`](#path_resolve)
- [`utf8_reset`](#utf8_reset)
- [`utf8_feed`](#utf8_feed)
- [`utf8_last_start`](#utf8_last_start)

## Types and constants

```c fragment
#define PATH_SIZE 256   // bytes for a path, '\0' included: the longest the kernel takes
```

UTF-8 helpers for line editors: turn typed bytes into whole, valid
characters, and find where the last character of a line starts (for
Backspace). Pure C, no ESP-IDF.

```c fragment
#define UTF8_MAX 4   // bytes in the longest character
```

Builds one character from bytes typed one at a time.

```c fragment
typedef struct {
    char buf[UTF8_MAX];   // the character so far
    size_t len;           // bytes in buf
    size_t need;          // bytes the character takes; 0 between characters
} utf8_decoder_t;
```

## path_resolve

### Synopsis

```c fragment
bool path_resolve(const char *cwd, const char *path, char *out, size_t size);
```

### Description

Resolve path (absolute, or relative to cwd) into a clean absolute path:
no ".", "..", repeated or trailing slashes. ".." at the root stays at the
root. An empty path gives cwd. False if the path does not fit in size
bytes ('\0' included) at any step, even a step later undone by "..";
out is then undefined.

## utf8_reset

### Synopsis

```c fragment
void utf8_reset(utf8_decoder_t *d);
```

### Description

Start with no character under way.

## utf8_feed

### Synopsis

```c fragment
size_t utf8_feed(utf8_decoder_t *d, char c);
```

### Description

Add one byte. Returns the length of the character now finished in d->buf
(1 for ASCII), or 0 while one is still under way or when bytes were
dropped. Malformed input is dropped silently: stray continuation bytes,
bytes that never start a character, overlong forms, surrogates, code
points above U+10FFFF. A character cut short by a byte that does not
continue it is dropped, and that byte starts over.

## utf8_last_start

### Synopsis

```c fragment
size_t utf8_last_start(const char *text, size_t len);
```

### Description

Where the last character of text[0..len) starts; 0 for empty text.
text is assumed valid UTF-8.
