# ctype.h

Character classes and case conversion.

## Functions

**Supported:** `isalnum`, `isalpha`, `isdigit`, `isspace`, `isupper`, `islower`, `isxdigit`, `isprint`, `ispunct`, `toupper`, `tolower`

**Not supported:** `isblank`, `iscntrl`, `isgraph`, `isascii`, `toascii`

## Notes

The macros in newlib's header use a table the system provides (`_ctype_`), so most calls cost no function call. Only the "C" locale exists.
