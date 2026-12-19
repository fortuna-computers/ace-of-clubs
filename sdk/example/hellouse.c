// hellouse: a sample program that uses a shared library of its own,
// libhello.so.1 (hellolib.c). On the board the loader would load
// /sys/lib/libhello.so.1 when hellouse starts (see hellolib.c).
#include <stdio.h>

int hello_greeting(char *buf, int size, const char *name);

int main(int argc, char **argv)
{
    char text[64];
    hello_greeting(text, sizeof text, argc > 1 ? argv[1] : "you");
    puts(text);
    return 0;
}
