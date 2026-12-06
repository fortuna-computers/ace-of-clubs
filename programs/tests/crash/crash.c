// crash MODE: makes the CPU fault one way; the kernel must end only this
// process (task 6.1), with the exit code of the matching Unix signal. Each
// mode prints nothing when the kernel does its job.
//
//   read     load from NULL                    139 (LoadProhibited)
//   write    store to NULL                     139 (StoreProhibited)
//   call     call a NULL function pointer      139 (InstFetchProhibited)
//   jump     jump into a data buffer           139 (InstFetchProhibited)
//   illegal  an illegal instruction            132 (IllegalInstruction)
//   divide   integer divide by zero            136 (IntegerDivideByZero)
//   bus      byte load from ROM code, which    135 (LoadStoreError)
//            takes only 32-bit loads (the S3 does unaligned loads in
//            hardware, so they never fault)
//   strlen   strlen(NULL): fault in a ROM C    139 (LoadProhibited)
//            library function the program called
//   deep     NULL load four calls deep (the debug console shows the callers)
//   leak     takes memory and a file first, then faults: all must come back
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// volatile keeps the compiler from proving the faults away.
static volatile uintptr_t null_address = 0;
static volatile int zero = 0;
static volatile int hundred = 100;   // GCC turns 1 / x into a compare, no division

static int fault_read(void)
{
    return *(volatile int *)null_address;
}

static int fault_write(void)
{
    *(volatile int *)null_address = 1;
    return 0;
}

static int fault_call(void)
{
    int (*volatile f)(void) = (int (*)(void))null_address;
    return f();
}

static int fault_jump(void)
{
    static uint32_t data[4];   // data memory: not executable
    int (*volatile f)(void) = (int (*)(void))(uintptr_t)data;
    return f();
}

static int fault_illegal(void)
{
    __asm__ volatile("ill");
    return 0;
}

static int fault_divide(void)
{
    return hundred / zero;
}

static int fault_bus(void)
{
    size_t (*volatile rom_function)(const char *) = strlen;   // in the chip's ROM
    return *(volatile uint8_t *)(uintptr_t)rom_function;
}

static int fault_strlen(void)
{
    return (int)strlen((const char *)null_address);
}

static int __attribute__((noinline)) deep(int level)
{
    if (level == 0)
        return fault_read();
    return deep(level - 1) + 1;   // + 1: no tail call, so each level stays a frame
}

static int fault_deep(void)
{
    return deep(3);
}

static int fault_leak(void)
{
    char *big = malloc(64 * 1024);
    FILE *f = fopen("crash.left", "w");
    if (big == NULL || f == NULL) {
        printf("crash leak: malloc %p, fopen %p\n", (void *)big, (void *)f);
        return 1;
    }
    memset(big, 1, 64 * 1024);
    fputs("written before the fault\n", f);
    return fault_read();
}

static const struct {
    const char *name;
    int (*fault)(void);
} modes[] = {
    { "read", fault_read },       { "write", fault_write },   { "call", fault_call },
    { "jump", fault_jump },       { "illegal", fault_illegal }, { "divide", fault_divide },
    { "bus", fault_bus },     { "strlen", fault_strlen },  { "deep", fault_deep },
    { "leak", fault_leak },
};

int main(int argc, char **argv)
{
    for (size_t i = 0; argc == 2 && i < sizeof modes / sizeof modes[0]; i++) {
        if (strcmp(argv[1], modes[i].name) == 0) {
            modes[i].fault();
            printf("crash %s: still running, no fault\n", argv[1]);
            return 1;
        }
    }
    fprintf(stderr, "usage: crash read|write|call|jump|illegal|divide|bus|strlen|deep|leak\n");
    return 2;
}
