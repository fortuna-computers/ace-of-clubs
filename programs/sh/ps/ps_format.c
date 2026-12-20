#include "ps_format.h"

#include <stdio.h>

static void state_text(const ace_proc_info_t *p, char *out, size_t n)
{
    switch (p->state) {
    case ACE_PROC_RUNNING: snprintf(out, n, "run"); break;
    case ACE_PROC_EXITED:  snprintf(out, n, "exit %d", p->exit_code); break;
    case ACE_PROC_KILLED:  snprintf(out, n, "killed"); break;
    default:               snprintf(out, n, "?"); break;
    }
}

void ps_format_header(char *out, size_t n)
{
    snprintf(out, n, "%5s %5s %-9s %3s %7s %s", "PID", "PPID", "STATE", "THR", "MEM", "NAME");
}

void ps_format_row(const ace_proc_info_t *p, char *out, size_t n)
{
    char state[16];
    state_text(p, state, sizeof state);
    size_t kb = (p->mem_psram + p->mem_fast + 1023) / 1024;
    snprintf(out, n, "%5d %5d %-9s %3d %6zuK %s", p->pid, p->parent, state, p->threads, kb, p->name);
}
