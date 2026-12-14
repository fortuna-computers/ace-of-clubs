#include "i2cgui_text.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ig_number(const char *text, long min, long max, long *out)
{
    char *end;
    errno = 0;
    long n = strtol(text, &end, 0);
    if (end == text || errno != 0)
        return -1;
    while (*end == ' ')
        end++;
    if (*end != '\0' || n < min || n > max)
        return -1;
    *out = n;
    return 0;
}

int ig_bytes(const char *text, uint8_t *out, int max, char *err, size_t err_size)
{
    int n = 0;
    const char *p = text;
    for (;;) {
        while (*p == ' ' || *p == ',')
            p++;
        if (*p == '\0')
            break;
        char tok[16];
        size_t len = strcspn(p, " ,");
        snprintf(tok, sizeof tok, "%.*s", (int)len, p);
        long v;
        if (len >= sizeof tok || ig_number(tok, 0, 255, &v) != 0) {
            snprintf(err, err_size, "bad byte '%.*s'", len < 12 ? (int)len : 12, p);
            return -1;
        }
        if (n == max) {
            snprintf(err, err_size, "more than %d bytes", max);
            return -1;
        }
        out[n++] = (uint8_t)v;
        p += len;
    }
    if (n == 0) {
        snprintf(err, err_size, "no bytes");
        return -1;
    }
    return n;
}

void ig_row(int addr, char *buf, size_t size)
{
    snprintf(buf, size, addr == IG_KERNEL_ADDR ? "0x%02x (kernel clock)" : "0x%02x", addr);
}

void ig_found_text(int n, char *buf, size_t size)
{
    if (n == 0)
        snprintf(buf, size, "No devices found.");
    else
        snprintf(buf, size, "Found %d device%s.", n, n == 1 ? "" : "s");
}

void ig_read_text(int n, int addr, int reg, char *buf, size_t size)
{
    if (reg < 0)
        snprintf(buf, size, "Read %d byte%s from 0x%02x.", n, n == 1 ? "" : "s", addr);
    else
        snprintf(buf, size, "Read %d byte%s from 0x%02x (register 0x%02x).", n,
                 n == 1 ? "" : "s", addr, reg);
}

void ig_write_text(int n, int addr, char *buf, size_t size)
{
    snprintf(buf, size, "Wrote %d byte%s to 0x%02x.", n, n == 1 ? "" : "s", addr);
}

void ig_error_text(int addr, int err, char *buf, size_t size)
{
    snprintf(buf, size, "0x%02x: %s", addr, strerror(err));
}

void ig_scan_error_text(int err, char *buf, size_t size)
{
    snprintf(buf, size, "Scan: %s", strerror(err));
}
