# locale.h

Locales. Only the "C" locale exists.

## Functions

**Supported:** `setlocale`, `localeconv`

## Different from POSIX

`setlocale` accepts `NULL`, `""` and `"C"`; any other name returns `NULL`.
