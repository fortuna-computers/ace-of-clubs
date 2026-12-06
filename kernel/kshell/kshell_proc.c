#include "kshell_proc.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "kshell_files.h"
#include "path.h"
#include "proc.h"

static const char *TAG = "kshell";

static void print_end(tty_t *tty, const char *name, int code)
{
    if (code == PROC_EXIT_KILLED)
        kshell_print(tty, "%s: killed\n", name);
    else if (code == PROC_EXIT_INTERRUPTED)
        return;   // the terminal already shows ^C
    else if (code != 0)
        kshell_print(tty, "%s: exit %d\n", name, code);
}

// Why a program could not start, for the user.
static void print_spawn_error(tty_t *tty, const char *name, int err)
{
    switch (err) {
    case -ENOENT:
        kshell_print(tty, "%s: no such command, or program in this directory (try help)\n", name);
        break;
    case -ENOEXEC:
        kshell_print(tty, "%s: not a program\n", name);
        break;
    case -ENOSYS:
        kshell_print(tty, "%s: uses a function the kernel lacks (the debug console names it)\n", name);
        break;
    default:
        kshell_print(tty, "%s: could not start: %s\n", name, strerror(-err));
    }
}

void kshell_run_program(tty_t *tty, int argc, char **argv)
{
    bool background = strcmp(argv[argc - 1], "&") == 0;
    if (background)
        argc--;
    if (argc == 0) {   // just "&"
        kshell_print(tty, "&: no program to run\n");
        return;
    }

    char path[PATH_SIZE];
    if (!path_resolve(kshell_cwd(), argv[0], path, sizeof path)) {
        kshell_print(tty, "%s: path too long (at most %d characters)\n", argv[0], PATH_SIZE - 1);
        return;
    }
    // Each program in its own group, named after its pid: Ctrl-C stops that
    // group (and what the program started in it), never kshell.
    int pid = proc_spawn_file(path, argc, argv, tty, NULL, PROC_PGID_NEW);
    if (pid < 0) {
        print_spawn_error(tty, argv[0], pid);
        return;
    }
    if (background) {
        kshell_print(tty, "[%d]\n", pid);
        return;
    }

    // The program gets the terminal as programs expect it: whole lines,
    // echoed, and Ctrl-C stops it. kshell edits its own lines in raw mode.
    unsigned mode = tty_get_mode(tty);
    tty_set_mode(tty, TTY_DEFAULT_MODE);
    tty_set_foreground(tty, pid);   // its group
    int code;
    int err = proc_wait(pid, &code);
    tty_set_foreground(tty, 0);
    tty_set_mode(tty, mode);
    if (err != 0) {
        ESP_LOGE(TAG, "waiting for %d %s: %s", pid, argv[0], strerror(-err));
        return;
    }
    print_end(tty, argv[0], code);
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
    // PSRAM and RAM: bytes the process holds there (see proc_info_t).
    // THR: its running threads.
    kshell_print(tty, "  PID  PARENT  STATE     THR     PSRAM     RAM  NAME\n");
    for (size_t i = 0; i < count; i++) {
        char buf[16];
        kshell_print(tty, "%5d  %6d  %-8s  %3d  %8zu  %6zu  %s\n", rows[i].pid, rows[i].parent,
                     state_text(&rows[i], buf, sizeof buf), rows[i].threads,
                     rows[i].mem_psram, rows[i].mem_fast, rows[i].name);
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
    int err = proc_kill((int)pid, PROC_EXIT_KILLED);
    if (err == -ESRCH)
        kshell_print(tty, "kill: %ld: no such running process\n", pid);
    else if (err == -EINVAL)
        kshell_print(tty, "kill: %ld: kshell cannot kill itself\n", pid);
    else if (err != 0)
        kshell_print(tty, "kill: %ld: %s\n", pid, strerror(-err));
}
