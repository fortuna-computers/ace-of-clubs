// ps_format: the text of one `ps` line (pure, host-tested).
#ifndef PS_FORMAT_H
#define PS_FORMAT_H

#include <stddef.h>

#include <ace/proc.h>

// The header line, same columns as ps_format_row().
void ps_format_header(char *out, size_t n);
// "  PID  PPID STATE      THR    MEM NAME": MEM is PSRAM + fast RAM in KB (rounded up).
void ps_format_row(const ace_proc_info_t *p, char *out, size_t n);

#endif
