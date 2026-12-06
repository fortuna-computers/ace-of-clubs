// hello: a sample Ace of Clubs program, built outside the firmware tree with
// the SDK (see ../README.md). Shows the program's arguments, its process id
// and a block of fast internal RAM from <ace.h>.
#include <ace.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    printf("Hello from an SDK program (Ace of Clubs API %d), pid %d\n",
           ACE_API_VERSION, (int)getpid());
    for (int i = 0; i < argc; i++)
        printf("argv[%d] = \"%s\"\n", i, argv[i]);

    // Freed by the kernel when the program ends, like every block it holds.
    char *fast = ace_malloc_fast(1024);
    if (fast == NULL) {
        fprintf(stderr, "hello: no internal RAM for 1 KB\n");
        return 1;
    }
    snprintf(fast, 1024, "%s", "1 KB of internal RAM");
    puts(fast);
    free(fast);
    return 0;
}
