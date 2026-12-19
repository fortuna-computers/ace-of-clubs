// libhello.so.1: a sample shared library, built with the SDK (see
// doc/developer/shared-libraries.md); hellouse calls it. The board looks a
// library up in /sys/lib (the ROM), so this one shows the build only: a
// library of your own on the SD card would need its path as its soname,
// which the SDK does not set yet.
#include <stdio.h>
#include <unistd.h>

// Writes a greeting for name into buf (size bytes); returns its length.
int hello_greeting(char *buf, int size, const char *name)
{
    return snprintf(buf, (size_t)size, "Hello, %s, from pid %d", name, (int)getpid());
}
