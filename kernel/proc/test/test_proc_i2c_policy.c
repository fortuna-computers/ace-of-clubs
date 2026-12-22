// Host test of proc_i2c_policy (18.20.2).
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "proc_i2c_policy.h"

#define HZ 100000

static const struct proc_i2c_owned clock_chip[] = { { 0x68, HZ, 0x08, 0x3F } };
static const struct proc_i2c_owned read_only[] = { { 0x68, HZ, 1, 0 } };

// The verdict on writing `n` data bytes from register `reg` (n 0: the pointer only).
static int write_at(const struct proc_i2c_owned *owned, int reg, size_t n)
{
    static uint8_t tx[1025];
    memset(tx, 0, sizeof tx);
    tx[0] = (uint8_t)reg;
    return proc_i2c_check(owned, 1, 0x68, HZ, tx, n + 1);
}

static void test_other_devices(void)
{
    const uint8_t tx[] = { 0, 1, 2 };
    assert(proc_i2c_check(clock_chip, 1, 0x40, 400000, tx, sizeof tx) == 0);
    assert(proc_i2c_check(clock_chip, 1, 0x69, HZ, NULL, 0) == 0);
}

static void test_reads(void)
{
    assert(proc_i2c_check(clock_chip, 1, 0x68, HZ, NULL, 0) == 0);
    const uint8_t regs[] = { 0x00, 0x07, 0x3F, 0xFF };
    for (size_t i = 0; i < sizeof regs; i++)
        assert(write_at(clock_chip, regs[i], 0) == 0);
}

static void test_speed(void)
{
    const uint8_t tx[] = { 0x08, 1 };
    assert(proc_i2c_check(clock_chip, 1, 0x68, HZ, tx, 2) == 0);
    assert(proc_i2c_check(clock_chip, 1, 0x68, HZ + 1, tx, 1) == EINVAL);
    assert(proc_i2c_check(clock_chip, 1, 0x68, 400000, tx, 1) == EINVAL);
    assert(proc_i2c_check(clock_chip, 1, 0x68, HZ + 1, tx, 2) == EINVAL);
    assert(proc_i2c_check(clock_chip, 1, 0x68, 400000, tx, 2) == EINVAL);
}

static void test_writes(void)
{
    assert(write_at(clock_chip, 0x08, 1) == 0);
    assert(write_at(clock_chip, 0x3F, 1) == 0);
    assert(write_at(clock_chip, 0x08, 56) == 0);

    assert(write_at(clock_chip, 0x00, 1) == EACCES);
    assert(write_at(clock_chip, 0x07, 1) == EACCES);
    assert(write_at(clock_chip, 0x07, 2) == EACCES);   // starts before the RAM
    assert(write_at(clock_chip, 0x3F, 2) == EACCES);   // would wrap to 0x00
    assert(write_at(clock_chip, 0x08, 57) == EACCES);
    assert(write_at(clock_chip, 0x40, 1) == EACCES);
    assert(write_at(clock_chip, 0xFF, 1) == EACCES);
    assert(write_at(clock_chip, 0x08, 1023) == EACCES);
}

static void test_no_writable_range(void)
{
    assert(write_at(read_only, 0x08, 0) == 0);
    assert(write_at(read_only, 0x00, 1) == EACCES);
    assert(write_at(read_only, 0x08, 1) == EACCES);
}

int main(void)
{
    test_other_devices();
    test_reads();
    test_speed();
    test_writes();
    test_no_writable_range();
    printf("test_proc_i2c_policy: ok\n");
    return 0;
}
