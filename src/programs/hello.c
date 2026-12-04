// hello: shows the program's arguments, to test argc/argv and stdout.
#include <stdio.h>

int hello_main(int argc, char **argv)
{
    printf("Hello, world!\n");
    for (int i = 0; i < argc; i++)
        printf("argv[%d] = \"%s\"\n", i, argv[i]);
    return 0;
}
