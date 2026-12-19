// dlmissing: a program that needs libdlmissing.so.1, which is not in the
// ROM: spawning it fails with ENOENT (16.58a, programs.t).
#include <stdio.h>

int libdlmissing_answer(void);

int main(void)
{
    printf("dlmissing ran: %d\n", libdlmissing_answer());
    return 0;
}
