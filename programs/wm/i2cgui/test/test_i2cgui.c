// Host test for the I2C GUI's parsing and texts (i2cgui_text.c).
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "i2cgui_text.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_number(void)
{
    long v = -5;
    CHECK(ig_number("0x50", 0, 255, &v) == 0 && v == 0x50);
    CHECK(ig_number("80", 0, 255, &v) == 0 && v == 80);
    CHECK(ig_number(" 0x50 ", 0, 255, &v) == 0 && v == 0x50);
    v = -5;
    CHECK(ig_number("0x", 0, 255, &v) == 0 || v == -5);   // strtol reads "0": either way, never garbage
    CHECK(ig_number("50x", 0, 255, &v) == -1);
    CHECK(ig_number("", 0, 255, &v) == -1);
    CHECK(ig_number("   ", 0, 255, &v) == -1);
    CHECK(ig_number("-1", 0, 255, &v) == -1);
    CHECK(ig_number("7", 8, 0x77, &v) == -1);
    CHECK(ig_number("0x78", 8, 0x77, &v) == -1);
    CHECK(ig_number("0x77", 8, 0x77, &v) == 0 && v == 0x77);
    CHECK(ig_number("0x7fffffffffffffff", 0, 255, &v) == -1);
    CHECK(ig_number("99999999999999999999999", 0, 255, &v) == -1);
}

static void test_bytes(void)
{
    uint8_t b[4];
    char err[64];
    CHECK(ig_bytes("0x10 0xff", b, 4, err, sizeof err) == 2 && b[0] == 0x10 && b[1] == 0xff);
    CHECK(ig_bytes("0x10,0xff", b, 4, err, sizeof err) == 2 && b[1] == 0xff);
    CHECK(ig_bytes("0x10, 0xff", b, 4, err, sizeof err) == 2);
    CHECK(ig_bytes("16", b, 4, err, sizeof err) == 1 && b[0] == 16);
    CHECK(ig_bytes("1,2,", b, 4, err, sizeof err) == 2);        // trailing comma ignored
    CHECK(ig_bytes("1,,2", b, 4, err, sizeof err) == 2);        // double comma skipped
    CHECK(ig_bytes("256", b, 4, err, sizeof err) == -1 && strcmp(err, "bad byte '256'") == 0);
    CHECK(ig_bytes("1 zz", b, 4, err, sizeof err) == -1 && strcmp(err, "bad byte 'zz'") == 0);
    CHECK(ig_bytes("", b, 4, err, sizeof err) == -1 && strcmp(err, "no bytes") == 0);
    CHECK(ig_bytes(" , ", b, 4, err, sizeof err) == -1);
    CHECK(ig_bytes("1 2 3 4", b, 4, err, sizeof err) == 4 && b[3] == 4);
    CHECK(ig_bytes("1 2 3 4 5", b, 4, err, sizeof err) == -1 && strcmp(err, "more than 4 bytes") == 0);
    CHECK(ig_bytes("1234567890123456789012345", b, 4, err, sizeof err) == -1);
}

static void test_texts(void)
{
    char s[IG_TEXT_MAX];
    ig_row(0x08, s, sizeof s);  CHECK(strcmp(s, "0x08") == 0);
    ig_row(0x50, s, sizeof s);  CHECK(strcmp(s, "0x50") == 0);
    ig_row(0x68, s, sizeof s);  CHECK(strcmp(s, "0x68 (kernel clock)") == 0);
    ig_row(0x77, s, sizeof s);  CHECK(strcmp(s, "0x77") == 0);
    ig_found_text(0, s, sizeof s);  CHECK(strcmp(s, "No devices found.") == 0);
    ig_found_text(1, s, sizeof s);  CHECK(strcmp(s, "Found 1 device.") == 0);
    ig_found_text(3, s, sizeof s);  CHECK(strcmp(s, "Found 3 devices.") == 0);
    ig_read_text(16, 0x50, -1, s, sizeof s);  CHECK(strcmp(s, "Read 16 bytes from 0x50.") == 0);
    ig_read_text(1, 0x50, 0x10, s, sizeof s);
    CHECK(strcmp(s, "Read 1 byte from 0x50 (register 0x10).") == 0);
    ig_write_text(2, 0x50, s, sizeof s);  CHECK(strcmp(s, "Wrote 2 bytes to 0x50.") == 0);
    ig_error_text(0x50, ENXIO, s, sizeof s);  CHECK(strncmp(s, "0x50: ", 6) == 0 && strlen(s) > 6);
    ig_scan_error_text(ENODEV, s, sizeof s);  CHECK(strncmp(s, "Scan: ", 6) == 0);
}

int main(void)
{
    test_number();
    test_bytes();
    test_texts();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
