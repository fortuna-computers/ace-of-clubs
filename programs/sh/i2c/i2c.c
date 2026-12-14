// i2c: the I2C bus from the shell (task 10.1; <ace/i2c.h>).
//
//   i2c scan
//       Print the address of every device that answers, one per line (hex).
//   i2c read [-s HZ] ADDR [REG] COUNT
//       Read COUNT bytes from the device at ADDR and print them in hex. With
//       REG, write that byte first (the register to start from), in the
//       same transaction.
//   i2c write [-s HZ] ADDR BYTE...
//       Write the bytes to the device at ADDR (usually a register, then
//       its new value).
//
// Numbers are C style: 0x68 is hex, 104 decimal. -s sets the bus clock
// (default 100 kHz, at most 400 kHz).
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ace/i2c.h>

static int usage(void)
{
    fprintf(stderr,
            "usage: i2c scan\n"
            "       i2c read [-s HZ] ADDR [REG] COUNT\n"
            "       i2c write [-s HZ] ADDR BYTE...\n");
    return 2;
}

// A number from text (0x.. hex, else decimal) within min..max, or -1.
static long number(const char *text, long min, long max)
{
    char *end;
    errno = 0;
    long n = strtol(text, &end, 0);
    return end != text && *end == '\0' && errno == 0 && n >= min && n <= max ? n : -1;
}

static int fail(long addr)
{
    fprintf(stderr, "i2c: 0x%02lx: %s\n", addr, strerror(errno));
    return 1;
}

static int scan_cmd(int argc)
{
    if (argc != 2)
        return usage();
    uint8_t found[ACE_I2C_ADDR_MAX + 1];
    int n = ace_i2c_scan(found, (int)sizeof found);
    if (n < 0) {
        fprintf(stderr, "i2c: scan: %s\n", strerror(errno));
        return 1;
    }
    for (int i = 0; i < n; i++)
        printf("%02x\n", found[i]);
    return 0;
}

// Parse "[-s HZ] ADDR" from argv[2] on; the index after them, or -1.
static int parse_target(int argc, char **argv, long *speed, long *addr)
{
    int i = 2;
    *speed = 0;
    if (i < argc && strcmp(argv[i], "-s") == 0) {
        if (i + 1 >= argc)
            return -1;
        *speed = number(argv[i + 1], ACE_I2C_SPEED_MIN, ACE_I2C_SPEED_MAX);
        if (*speed < 0) {
            fprintf(stderr, "i2c: %s: not a speed in %d..%d Hz\n", argv[i + 1],
                    ACE_I2C_SPEED_MIN, ACE_I2C_SPEED_MAX);
            return -1;
        }
        i += 2;
    }
    if (i >= argc)
        return -1;
    *addr = number(argv[i], 0, 0x7f);
    if (*addr < 0) {
        fprintf(stderr, "i2c: %s: not an address in 0x00..0x7f\n", argv[i]);
        return -1;
    }
    return i + 1;
}

static int read_cmd(int argc, char **argv)
{
    long speed, addr;
    int i = parse_target(argc, argv, &speed, &addr);
    if (i < 0 || argc - i < 1 || argc - i > 2)
        return usage();
    uint8_t reg = 0;
    size_t txlen = 0;
    if (argc - i == 2) {
        long r = number(argv[i++], 0, 0xff);
        if (r < 0)
            return usage();
        reg = (uint8_t)r;
        txlen = 1;
    }
    long count = number(argv[i], 1, ACE_I2C_LEN_MAX);
    if (count < 0) {
        fprintf(stderr, "i2c: %s: not a count in 1..%d\n", argv[i], ACE_I2C_LEN_MAX);
        return 2;
    }
    uint8_t buf[ACE_I2C_LEN_MAX];
    if (ace_i2c_transfer((int)addr, (uint32_t)speed, &reg, txlen, buf, (size_t)count) != 0)
        return fail(addr);
    for (long j = 0; j < count; j++)
        printf("%02x%c", buf[j], j + 1 == count || j % 16 == 15 ? '\n' : ' ');
    return 0;
}

static int write_cmd(int argc, char **argv)
{
    long speed, addr;
    int i = parse_target(argc, argv, &speed, &addr);
    if (i < 0 || i >= argc || argc - i > ACE_I2C_LEN_MAX)
        return usage();
    uint8_t buf[ACE_I2C_LEN_MAX];
    size_t len = 0;
    for (; i < argc; i++) {
        long b = number(argv[i], 0, 0xff);
        if (b < 0) {
            fprintf(stderr, "i2c: %s: not a byte\n", argv[i]);
            return 2;
        }
        buf[len++] = (uint8_t)b;
    }
    if (ace_i2c_transfer((int)addr, (uint32_t)speed, buf, len, NULL, 0) != 0)
        return fail(addr);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return usage();
    if (strcmp(argv[1], "scan") == 0)
        return scan_cmd(argc);
    if (strcmp(argv[1], "read") == 0)
        return read_cmd(argc, argv);
    if (strcmp(argv[1], "write") == 0)
        return write_cmd(argc, argv);
    return usage();
}
