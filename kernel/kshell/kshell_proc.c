#include "kshell_proc.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>

#include "esp_log.h"
#include "esp_vfs.h"
#include "kshell_con.h"
#include "proc.h"

static const char *TAG = "kshell";

// Pids to kill on exit (no repeats).
static int to_kill[PROC_MAX];
static size_t to_kill_count;

static bool will_kill(int pid)
{
    for (size_t i = 0; i < to_kill_count; i++)
        if (to_kill[i] == pid)
            return true;
    return false;
}

static const char *state_text(const proc_info_t *p, char *buf, size_t size)
{
    if (p->state == PROC_RUNNING && will_kill(p->pid))
        return "to kill";
    switch (p->state) {
    case PROC_RUNNING: return "running";
    case PROC_KILLED:  return "killed";
    case PROC_EXITED:  snprintf(buf, size, "exit %d", p->exit_code); return buf;
    }
    return "?";
}

#define FD_DUMP_SIZE 4096   // esp_vfs_dump_fds() text: about 22 bytes per open fd

// How many entries of ESP-IDF's one fd table (FD_SETSIZE, shared by every
// file and socket of the system) files use, from its dump: lines "(/sd) -
// 0x5 - 0x2" for files, "(socket) - ..." for each entry of lwIP's range,
// which the dump lists whether a socket is open there or not (so the dump
// cannot say how many sockets are open). Sizes the split between sockets
// and files (networking.md "Socket and TLS limits").
static void print_vfs_fds(void)
{
    char *dump = calloc(1, FD_DUMP_SIZE);
    FILE *f = dump != NULL ? fmemopen(dump, FD_DUMP_SIZE - 1, "w") : NULL;
    if (f == NULL) {
        kshell_print("descriptors: no memory to read the table\n");
        free(dump);
        return;
    }
    esp_vfs_dump_fds(f);
    fclose(f);
    int files = 0, socket_slots = 0;
    for (const char *line = dump; *line != '\0';) {
        if (strncmp(line, "(socket)", 8) == 0)
            socket_slots++;
        else if (line[0] == '(')
            files++;
        const char *end = strchr(line, '\n');
        if (end == NULL)
            break;
        line = end + 1;
    }
    free(dump);
    kshell_print("descriptors: %d files open of %d (%d of %d kept for sockets)\n",
                 files, FD_SETSIZE - socket_slots, socket_slots, FD_SETSIZE);
}

void kshell_cmd_ps(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print("usage: ps\n");
        return;
    }
    proc_info_t rows[PROC_MAX];
    size_t count = proc_list(rows, PROC_MAX);
    // PSRAM and RAM: bytes the process holds there (see proc_info_t).
    // THR: its running threads.
    kshell_print("  PID  PARENT  STATE     THR     PSRAM     RAM  NAME\n");
    for (size_t i = 0; i < count; i++) {
        char buf[16];
        kshell_print("%5d  %6d  %-8s  %3d  %8zu  %6zu  %s\n", rows[i].pid, rows[i].parent,
                     state_text(&rows[i], buf, sizeof buf), rows[i].threads,
                     rows[i].mem_psram, rows[i].mem_fast, rows[i].name);
    }
    print_vfs_fds();
}

// Whether pid is a running process.
static bool is_running(int pid)
{
    proc_info_t rows[PROC_MAX];
    size_t count = proc_list(rows, PROC_MAX);
    for (size_t i = 0; i < count; i++)
        if (rows[i].pid == pid)
            return rows[i].state == PROC_RUNNING;
    return false;
}

void kshell_cmd_kill(int argc, char **argv)
{
    if (argc != 2) {
        kshell_print("usage: kill PID\n");
        return;
    }
    char *end;
    long pid = strtol(argv[1], &end, 10);
    if (*end != '\0' || end == argv[1] || pid <= 0 || pid > INT32_MAX) {
        kshell_print("kill: %s: bad pid (expected a number, see ps)\n", argv[1]);
        return;
    }
    if (!is_running((int)pid)) {
        kshell_print("kill: %ld: no such running process\n", pid);
        return;
    }
    if (!will_kill((int)pid))
        to_kill[to_kill_count++] = (int)pid;   // fits: at most PROC_MAX processes
    kshell_print("kill: %ld will be killed when kshell exits\n", pid);
}

void kshell_apply_kills(void)
{
    for (size_t i = 0; i < to_kill_count; i++) {
        int err = proc_kill(to_kill[i], PROC_EXIT_KILLED);
        if (err == 0)
            ESP_LOGI(TAG, "killed %d", to_kill[i]);
        else
            ESP_LOGW(TAG, "kill %d: %s", to_kill[i], strerror(-err));
    }
    to_kill_count = 0;
}
