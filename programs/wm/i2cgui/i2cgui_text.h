// The I2C GUI's parsing and texts (task 10.2): plain C with no ui calls, so
// they are host-tested (programs/wm/i2cgui/test/test_i2cgui.c).
#pragma once

#include <stddef.h>
#include <stdint.h>

#define IG_KERNEL_ADDR 0x68       // the kernel's DS1307 (EACCES): marked in the list
#define IG_TEXT_MAX 96            // a status text or a row, with its NUL

// A C-style number ("0x50", "80") within min..max, spaces around allowed.
// 0 and *out, or -1.
int ig_number(const char *text, long min, long max, long *out);

// Numbers 0..255 separated by spaces and/or commas (an empty item between
// two commas is skipped). Returns how many went into out (1..max), or -1
// with err ("bad byte 'zz'", "no bytes", "more than N bytes") filled in.
int ig_bytes(const char *text, uint8_t *out, int max, char *err, size_t err_size);

// A list row: "0x50", and "0x68 (kernel clock)" for the kernel's device.
void ig_row(int addr, char *buf, size_t size);

// Status line texts.
void ig_found_text(int n, char *buf, size_t size);
void ig_read_text(int n, int addr, int reg, char *buf, size_t size);   // reg < 0: none
void ig_write_text(int n, int addr, char *buf, size_t size);
void ig_error_text(int addr, int err, char *buf, size_t size);         // "0x50: No such ..."
void ig_scan_error_text(int err, char *buf, size_t size);              // "Scan: ..."

// Editing (10.3b). The offsets where now differs from old, ascending, into
// out (room for n); returns how many.
int ig_changes(const uint8_t *old, const uint8_t *now, size_t n, uint16_t *out);
void ig_changed_text(int n, char *buf, size_t size);       // "3 bytes changed (not written)."
void ig_wrote_text(int n, const uint8_t *bad, int nbad, char *buf, size_t size);
                                                            
void ig_stopped_text(int reg, int err, char *buf, size_t size);
void ig_discard_text(int n, char *buf, size_t size);       // "Discard 3 unwritten changes?"
