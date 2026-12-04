// upper: reads lines and prints them in capitals until an empty line or
// end of input, to test stdin.
#include <ctype.h>
#include <stdio.h>
#include <string.h>

int upper_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    char line[128];
    while (fgets(line, sizeof line, stdin) != NULL && strcmp(line, "\n") != 0) {
        for (char *c = line; *c != '\0'; c++)
            *c = (char)toupper((unsigned char)*c);
        fputs(line, stdout);
    }
    return 0;
}
