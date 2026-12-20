// Host test for ps_format.c.
#include <stdio.h>
#include <string.h>

#include "ps_format.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void)
{
    char out[96];
    ace_proc_info_t p = { .pid = 7, .parent = 3, .state = ACE_PROC_RUNNING, .threads = 2,
                          .mem_psram = 2048, .mem_fast = 1 };
    strcpy(p.name, "sleep");

    ps_format_header(out, sizeof out);
    CHECK(strcmp(out, "  PID  PPID STATE     THR     MEM NAME") == 0);

    ps_format_row(&p, out, sizeof out);
    CHECK(strcmp(out, "    7     3 run         2      3K sleep") == 0);   // 2049 bytes round up to 3 KB

    p.state = ACE_PROC_EXITED; p.exit_code = 4; p.threads = 0; p.mem_psram = 0; p.mem_fast = 0;
    ps_format_row(&p, out, sizeof out);
    CHECK(strcmp(out, "    7     3 exit 4      0      0K sleep") == 0);

    p.state = ACE_PROC_KILLED;
    ps_format_row(&p, out, sizeof out);
    CHECK(strstr(out, " killed ") != NULL);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
