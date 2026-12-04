// Command-line parsing for kshell: plain C, no ESP-IDF, host-tested.
// All numbers are hex, with an optional 0x prefix.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Bytes `ram ADDR` shows when no end is given: 40 lines of 16.
#define KSHELL_DEFAULT_DUMP_LEN (32u * 20u)

// Split line in place into whitespace-separated words. Returns the number
// of words, or -1 if there are more than max.
int kshell_split(char *line, char *argv[], int max);

// Parse a hex number of up to 32 bits ("3FC8", "0x3fc8"). False if text is
// empty, has a non-hex character or overflows.
bool kshell_parse_hex(const char *text, uint32_t *value);

// Parse "ADDR" (KSHELL_DEFAULT_DUMP_LEN bytes from ADDR, clipped at the top
// of the address space) or "START..END" (both included). Returns NULL on
// success, else an error message naming what was wrong.
const char *kshell_parse_range(const char *text, uint32_t *start, uint32_t *end);
