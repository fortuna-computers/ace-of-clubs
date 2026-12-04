#include "kshell_proc.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "kshell_files.h"
#include "proc.h"
#include "programs.h"

static const char *TAG = "kshell";

static void print_end(tty_t *tty, const char *name, int code)
{
    if (code == PROC_EXIT_KILLED)
        kshell_print(tty, "%s: killed\n", name);
    else if (code != 0)
        kshell_print(tty, "%s: exit %d\n", name, code);
}

bool kshell_run_program(tty_t *tty, int argc, char **argv)
{
    const program_t *program = program_find(argv[0]);
    if (program == NULL)
        return false;

    bool background = strcmp(argv[argc - 1], "&") == 0;
    if (background)
        argc--;
    if (argc == 0)   // just "&": not reached, "&" is no program name
        return false;

    int pid = proc_spawn(program->name, program->main, argc, argv, tty);
    if (pid < 0) {
        kshell_print(tty, "%s: could not start: %s\n", program->name, strerror(-pid));
        return true;
    }
    if (background) {
        kshell_print(tty, "[%d]\n", pid);
        return true;
    }

    // The program gets the terminal as programs expect it: whole lines,
    // echoed. kshell edits its own lines in raw mode.
    unsigned mode = tty_get_mode(tty);
    tty_set_mode(tty, TTY_DEFAULT_MODE);
    int code;
    int err = proc_wait(pid, &code);
    tty_set_mode(tty, mode);
    if (err != 0) {
        ESP_LOGE(TAG, "waiting for %d %s: %s", pid, program->name, strerror(-err));
        return true;
    }
    print_end(tty, program->name, code);
    return true;
}

void kshell_reap_jobs(tty_t *tty)
{
    int self = proc_self();
    proc_info_t rows[PROC_MAX];
    size_t count = proc_list(rows, PROC_MAX);
    for (size_t i = 0; i < count; i++) {
        if (rows[i].parent != self || rows[i].state == PROC_RUNNING)
            continue;
        int code;
        if (proc_wait(rows[i].pid, &code) != 0)
            continue;
        if (code == PROC_EXIT_KILLED)
            kshell_print(tty, "[%d] %s killed\n", rows[i].pid, rows[i].name);
        else
            kshell_print(tty, "[%d] %s done (exit %d)\n", rows[i].pid, rows[i].name, code);
    }
}

static const char *state_text(const proc_info_t *p, char *buf, size_t size)
{
    switch (p->state) {
    case PROC_RUNNING: return "running";
    case PROC_KILLED:  return "killed";
    case PROC_EXITED:  snprintf(buf, size, "exit %d", p->exit_code); return buf;
    }
    return "?";
}

void kshell_cmd_ps(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: ps\n");
        return;
    }
    proc_info_t rows[PROC_MAX];
    size_t count = proc_list(rows, PROC_MAX);
    kshell_print(tty, "  PID  PARENT  STATE     NAME\n");
    for (size_t i = 0; i < count; i++) {
        char buf[16];
        kshell_print(tty, "%5d  %6d  %-8s  %s\n", rows[i].pid, rows[i].parent,
                     state_text(&rows[i], buf, sizeof buf), rows[i].name);
    }
}

void kshell_cmd_kill(tty_t *tty, int argc, char **argv)
{
    if (argc != 2) {
        kshell_print(tty, "usage: kill PID\n");
        return;
    }
    char *end;
    long pid = strtol(argv[1], &end, 10);
    if (*end != '\0' || end == argv[1] || pid <= 0 || pid > INT32_MAX) {
        kshell_print(tty, "kill: %s: bad pid (expected a number, see ps)\n", argv[1]);
        return;
    }
    int err = proc_kill((int)pid);
    if (err == -ESRCH)
        kshell_print(tty, "kill: %ld: no such running process\n", pid);
    else if (err == -EINVAL)
        kshell_print(tty, "kill: %ld: kshell cannot kill itself\n", pid);
    else if (err != 0)
        kshell_print(tty, "kill: %ld: %s\n", pid, strerror(-err));
}
