// `#!` lines: which interpreter runs a script (16.7b). Pure parsing, no I/O.
#pragma once

#include <stddef.h>

#define PROC_SHEBANG_HEAD 130   // bytes of the file to read: "#!" + 127 + '\n'
#define PROC_SHEBANG_MAX  128   // size of the interp and arg buffers

// Parse the first n bytes of a file (head). Returns 0 when it is not a `#!` file,
// 1 when it is (interp filled, arg filled, "" when there is none), -ENOEXEC when the
// line is malformed (empty interpreter) or longer than 127 bytes.
int proc_shebang_parse(const char *head, size_t n, char interp[PROC_SHEBANG_MAX],
                       char arg[PROC_SHEBANG_MAX]);
