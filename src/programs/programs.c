#include "programs.h"

#include <string.h>

int hello_main(int argc, char **argv);
int count_main(int argc, char **argv);
int upper_main(int argc, char **argv);

const program_t programs[] = {
    { "hello", hello_main,
      "  hello [ARG...]     say hello and show the arguments\n" },
    { "count", count_main,
      "  count N            count from 1 to N, one number a second\n" },
    { "upper", upper_main,
      "  upper              type lines, see them in capitals; an empty line ends\n" },
};

const size_t program_count = sizeof programs / sizeof programs[0];

const program_t *program_find(const char *name)
{
    for (size_t i = 0; i < program_count; i++)
        if (strcmp(programs[i].name, name) == 0)
            return &programs[i];
    return NULL;
}
